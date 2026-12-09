// SPDX-License-Identifier: GPL-3.0-only
// Dr. Drago's own vehicle in the game window: following his holder (seg2:9F61) and
// drawing his frames (seg2:AF38); the vehicle itself is src/drago_vehicle.cpp.
#include "game_screen.hpp"

#include <algorithm>
#include <iostream>

namespace dtvr {

void GameScreen::advanceDrago(int ticks) {
    // The stage change places him (seg2:9C97 from seg2:1535) only after the stage
    // announcement seg7:372F has closed (seg2:1486-154A); a computer's turn reaches the
    // placement at once, so the window holds it until the announcement is over. He stands
    // meanwhile, as beside the holder who stands on the destination.
    if (dragoPlacementHold_ && game_.dragoPlacements() != dragoPlacementsSeen_) return;
    const int holder = game_.drago().holder;
    if (holder < 0 || holder >= kPlayerSlots || shownField_[size_t(holder)] < 0) { // DS:9CFC = 0xFF
        dragoVehicle_.reset();
        dragoTrailFeed_.clear();
        dragoHolderSeen_ = -1;
        dragoFormChangesSeen_ = game_.dragoFormChanges(); // nothing to drive without him
        dragoHandOversSeen_ = game_.dragoHandOvers();
        return;
    }
    const SDL_Point at = shown_[size_t(holder)];
    const DragoCellProperties cell = [this](int x, int y) { return game_.cellProperties(x, y); };
    const MapViewSize size = viewSize();
    const DragoContext ctx{at.x, at.y, game_.playerField(holder), board_, cell,
                           DragoView{origin_.x * 16, origin_.y * 16, size.width, size.height}};
    const int form = std::clamp(game_.drago().form, 0, 2);
    if (!dragoVehicle_.placed() || game_.dragoPlacements() != dragoPlacementsSeen_) { // seg2:9C97
        dragoVehicle_.reset();
        dragoVehicle_.place(form, at.x, at.y, game_.facing(holder), ctx.holderField, board_, cell);
        dragoTrailFeed_.clear(); // seg2:9CB0 clears the trail after the drive's pushes
        dragoFormChangesSeen_ = game_.dragoFormChanges(); // placed in the current form
        dragoHandOversSeen_ = game_.dragoHandOvers();
        dragoHolderSeen_ = holder;
    } else if (!dragoVehicle_.travelling()) {
        // rally.exe runs his travels one after the other: Hau ab waits in seg2:B55E and the
        // form change in seg2:B454 until DS:96A0 = 1, so the next one starts from where the
        // last one ended. The game can reach both in one frame here (a Hau ab that ends the
        // turn, then the next holder's turn start); a travel started over a running one
        // made him head straight from the old holder across the map.
        if (game_.dragoHandOvers() != dragoHandOversSeen_) { // Hau ab: seg2:B4E3
            dragoVehicle_.startHandOver(game_.dragoHandOverFrom(), ctx);
            dragoHandOversSeen_ = game_.dragoHandOvers();
        } else if (holder != dragoHolderSeen_) { // seg2:B33E / B38D: handed over at a meeting
            dragoVehicle_.trail().push(ctx.holderField);
        }
        dragoHolderSeen_ = holder;
        if (!dragoVehicle_.travelling() && game_.dragoFormChanges() != dragoFormChangesSeen_) { // seg2:9804
            if (!dragoVehicle_.startFormChange(form, game_.dragoStartSide(), ctx))
                dragoVehicle_.setForm(form); // no start field or route: switch in place
            dragoFormChangesSeen_ = game_.dragoFormChanges();
        }
    }
    if (!dragoVehicle_.travelling() && game_.dragoFormChanges() == dragoFormChangesSeen_ && dragoVehicle_.form() != form)
        dragoVehicle_.setForm(form);
    dragoPlacementsSeen_ = game_.dragoPlacements();
    for (int t = 0; t < ticks; ++t) { // seg2:1C6C drive, then seg2:1C71 Dr. Drago
        const DragoPass& pass = dragoPasses_[size_t(t)];
        dragoTrailFeed_.apply(t, dragoVehicle_);
        const SDL_Point h = pass.holder.x >= 0 ? pass.holder : at;
        const DragoContext passCtx{h.x, h.y, ctx.holderField, board_, cell,
                                   DragoView{pass.origin.x * 16, pass.origin.y * 16, size.width, size.height}};
        dragoVehicle_.movePass(passCtx);
    }
    dragoTrailFeed_.endFrame(ticks);
    // Gone back (prepareDragoPasses): his frames stay those the animation clock counted.
    if (dragoAnimRestore_) dragoVehicle_.adoptAnimation(*dragoAnimRestore_);
    dragoAnimRestore_.reset();
    animateDrago();
}

// RECOMP (round mp-net-parity8, drago_rewind.hpp): the passes Dr. Drago runs this frame. A
// network window that waits at a view point for the owner's drive-on keeps his state of each
// frame start; when the owner's pass comes (ViewPassMessage::since, protocol 23) and the
// current vehicle drives the passes it missed, Dr. Drago goes back to the frame start not
// after that pass and runs every pass since again with the holder's position of that pass
// (standing before the owner's pass, driving after it): hotseat's order seg2:1C6C / 1C71.
// Returns the passes before the frame's own.
int GameScreen::prepareDragoPasses(int ticks) {
    dragoLead_ = 0;
    dragoAnimRestore_.reset();
    const int p = game_.currentPlayer();
    const bool waiting = frameClock_ && viewStop_ && p >= 0 && p < kPlayerSlots && followSlots_[size_t(p & 7)]
                         && !game_.isComputer(p) && dragoVehicle_.placed() && !balloon_.active()
                         && !(dragoPlacementHold_ && game_.dragoPlacements() != dragoPlacementsSeen_);
    const ViewPass* passed = waiting ? ownerPassed(viewCell_) : nullptr;
    const DragoRewindKey key{game_.drago().holder, game_.dragoPlacements(), game_.dragoFormChanges(),
                             game_.dragoHandOvers()};
    const uint32_t first = passesSince_ / kVehicleTickMs;
    if (passed) {
        const uint32_t since = passed->since / kVehicleTickMs;
        const DragoRewind::Frame* f = since <= first && first - since <= uint32_t(kMaxMissedPasses)
                                          ? dragoRewind_.find(since, key) : nullptr;
        if (f && !dragoVehicle_.travelling() && first - f->firstPass <= uint32_t(2 * kMaxMissedPasses)) {
            dragoAnimRestore_ = dragoVehicle_.animState();
            dragoVehicle_ = f->vehicle;
            dragoTrailFeed_ = f->feed;
            dragoLead_ = int(first - f->firstPass);
            if (trace_)
                std::cerr << "TRACE drago rewind first=" << first << " since=" << since << " from=" << f->firstPass
                          << " lead=" << dragoLead_ << "\n";
        }
    }
    if (waiting && !passed) dragoRewind_.record(first, dragoVehicle_, dragoTrailFeed_, key);
    else dragoRewind_.clear();
    dragoPasses_.assign(size_t(dragoLead_ + ticks), DragoPass{SDL_Point{-1, -1}, origin_});
    return dragoLead_;
}

void GameScreen::animateDrago() {
    // The frames follow the animation clock like the vehicles' (seg2:4F7D -> AF38, the
    // countdown DS:9D0D at seg2:B0D9).
    const uint32_t pass = animClock_.now() / kVehicleTickMs;
    if (!dragoAnimStarted_) dragoAnimPass_ = pass, dragoAnimStarted_ = true;
    adoptHostDrago(pass);
    for (; dragoAnimPass_ < pass; ++dragoAnimPass_) dragoVehicle_.animatePass();
    // The anchor the clients take: a new one only when a record is set, so the frames of the
    // passes between follow from it (and the host's state does not change every few passes).
    DragoAnimState now = dragoVehicle_.animState();
    if (!now.sameRecords(dragoAnchor_) || dragoVehicle_.selections() != dragoSelections_) {
        now.pass = dragoAnimPass_;
        dragoAnchor_ = now;
    }
    dragoSelections_ = dragoVehicle_.selections();
}

// RECOMP, a network client (protocol 22): the host's frames of the same records whenever this
// window's anchor is another (a record changed here, or the host sent a new one); the passes
// since then follow on this window's (the host's) clock, and its anchor is the host's.
void GameScreen::adoptHostDrago(uint32_t pass) {
    if (hostDrago_ && *hostDrago_ != dragoAnchor_ && hostDrago_->pass <= pass
        && dragoVehicle_.adoptAnimation(*hostDrago_)) {
        dragoAnimPass_ = hostDrago_->pass;
        dragoAnchor_ = *hostDrago_;
    }
}

// RECOMP (round mp-net-parity11, Z4_dp2 / dp5 / dp8): the host's anchor comes with its frame's
// input part, after this window's frame logic (GameWindow::followHost); the host drew that
// frame with it. Taken here at once, a client's first picture after a resume no longer shows
// the frames its own first passes ran (a running pose where the host's stood at its start).
void GameScreen::followDragoAnimation(const DragoAnimState& host) {
    hostDrago_ = host;
    if (!dragoAnimStarted_ || !dragoVehicle_.placed()) return;
    const uint32_t pass = animClock_.now() / kVehicleTickMs;
    adoptHostDrago(pass);
    for (; dragoAnimPass_ < pass; ++dragoAnimPass_) dragoVehicle_.animatePass();
}

void GameScreen::noteDragoPass(int player, int pass, SDL_Point at) {
    for (size_t k = size_t(std::max(pass, 0)); k < dragoPasses_.size(); ++k) {
        if (player == game_.drago().holder) dragoPasses_[k].holder = at;
        if (player == game_.currentPlayer()) dragoPasses_[k].origin = origin_; // seg2:239F scrolls
    }
}

void GameScreen::queueDragoTrail(int player, int field, int pass) {
    // seg2:1FD5 / 20A7: only the current player's drive when he holds Dr. Drago; the
    // view-point stop ([bp-4], seg2:1DE2) never applies on a field cell: none of the 700
    // fields lies on a cell with bit 0x10 (europe.map / europe.pit of the German release).
    if (player == game_.currentPlayer() && player == game_.drago().holder && dragoVehicle_.placed())
        dragoTrailFeed_.queue(field, pass);
}

void GameScreen::drawDrago(const SDL_Rect& target, SDL_Point origin, int z,
                           const std::vector<DragoVehicle::Sprite>& sprites) {
    // seg2:9BAE frees the old form's SBS file and loads the new one's (F_BIKE / F_CAR /
    // F_BLIMP by DS:9CFD); seg6:406D finds a frame only in a loaded file, and seg2:3D9C
    // enters nothing for a frame that was not found (seg2:3DB0). So a record left from an
    // earlier form (the rockets DS:9D1C after the car) draws nothing.
    SpriteSet& set = dragoSprites_[size_t(std::clamp(dragoVehicle_.form(), 0, 2))];
    for (const DragoVehicle::Sprite& s : sprites) {
        SDL_Texture* t = find(set, s.frame);
        if (!t) continue;
        int w = 0, h = 0;
        SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
        const SDL_Rect box{target.x + (s.x - origin.x - kSpriteShift) * z,
                           target.y + (s.y - origin.y - kSpriteShift) * z, w * z, h * z};
        SDL_RenderCopy(renderer_, t, nullptr, &box);
        if (s.foreground) // seg2:4150 ff.: the foreground of the cells under the drawn frame
            foreground_.overlay(renderer_, SDL_Rect{s.x - kSpriteShift, s.y - kSpriteShift, w, h}, target, z);
    }
}

} // namespace dtvr
