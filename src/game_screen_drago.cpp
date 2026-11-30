// SPDX-License-Identifier: GPL-3.0-only
// Dr. Drago's own vehicle in the game window: following his holder (seg2:9F61) and
// drawing his frames (seg2:AF38); the vehicle itself is src/drago_vehicle.cpp.
#include "game_screen.hpp"

#include <algorithm>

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
    for (int t = 0; t < ticks; ++t) dragoVehicle_.movePass(ctx); // seg2:1C71
    // The frames follow the animation clock like the vehicles' (seg2:4F7D -> AF38).
    const uint32_t pass = animClock_.now() / kVehicleTickMs;
    if (!dragoAnimStarted_) dragoAnimPass_ = pass, dragoAnimStarted_ = true;
    for (; dragoAnimPass_ < pass; ++dragoAnimPass_) dragoVehicle_.animatePass();
}

void GameScreen::drawDrago(const SDL_Rect& target, SDL_Point origin, int z) {
    // seg2:9BAE frees the old form's SBS file and loads the new one's (F_BIKE / F_CAR /
    // F_BLIMP by DS:9CFD); seg6:406D finds a frame only in a loaded file, and seg2:3D9C
    // enters nothing for a frame that was not found (seg2:3DB0). So a record left from an
    // earlier form (the rockets DS:9D1C after the car) draws nothing.
    const SpriteSet& set = dragoSprites_[size_t(std::clamp(dragoVehicle_.form(), 0, 2))];
    for (const DragoVehicle::Sprite& s : dragoVehicle_.sprites()) {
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
