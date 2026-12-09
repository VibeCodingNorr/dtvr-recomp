// SPDX-License-Identifier: GPL-3.0-only
// The drive of one vehicle per frame (seg2:1C37): its steps, passes, plane, view points and
// the arrival on a field. Split from game_screen.cpp (round mp-net-vehicle-drive).
#include "game_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace dtvr {

namespace {

constexpr int kVehicleWidth = 48, kVehicleHeight = 32; // frames of sbs/<letter>.sbs
constexpr int kVehiclePixelsPerTick = 2 << 1;

LegPoint legPoint(SDL_Point p) { return LegPoint{p.x, p.y}; }
SDL_Point sdlPoint(LegPoint p) { return SDL_Point{p.x, p.y}; }

} // namespace

// A step along a link starts: the drive leaves `from` for `to`.
void GameScreen::startStep(int p, int from, int to, Uint32 now, int pass) {
    if (trace_)
        std::cerr << "TRACE step p=" << p << " " << from << "->" << to << " pres=" << now
                  << " pass=" << int64_t(passesSince_ / kVehicleTickMs) + pass - dragoLead_ << "\n";
    stepPending_[size_t(p)] = true; // consumed by the next movement tick
    labelField_ = -1;               // seg2:1F36: leaving a field clears DS:B632
    queueDragoTrail(p, from, pass); // seg2:1FF5: the field the holder leaves
    if (p == game_.currentPlayer()) viewPassed_ = SDL_Point{-1, -1};
}

// The game's field of `p` changed from `from` to `field` since the last frame.
void GameScreen::registerStep(int p, int from, int field, int ticks, Uint32 now) {
    const Field& f = board_.fields[size_t(field)];
    const SDL_Point gameTarget = vehicleTarget(p);
    SDL_Point& at = shown_[size_t(p)];
    VehicleLegs& legs = legs_[size_t(p)];
    auto linkedStep = [this](int a, int b) {
        if (a < 0) return false;
        for (int16_t n : board_.fields[size_t(a)].next)
            if (n == b) return true;
        return false;
    };
    // RECOMP, a network client (round mp-net-parity9): host frames taken at once
    // (NetClientSession::catchUp) bring their states together; every step of them starts on the
    // pass the host's drive started it (FieldMark), not on this frame's first: the vehicle
    // stands on the field between as the host's did, and drives every field. Clamped to this
    // frame's passes; without marks (the host's own window, a step of this machine's own) a
    // step starts as before.
    const uint32_t first = passesSince_ / kVehicleTickMs;
    const uint32_t lastPass = first + uint32_t(std::max(ticks, 0));
    auto notBefore = [&](uint32_t since) { return std::min(since / kVehicleTickMs, lastPass); };
    const std::vector<FieldStep> chain = frameClock_ && from >= 0 ? fieldSteps(fieldMarks_, p, from, field)
                                                                  : std::vector<FieldStep>{};
    bool chainLinked = chain.size() > 1;
    for (const FieldStep& c : chain) chainLinked = chainLinked && linkedStep(c.from, c.to);
    if (chainLinked) { // each a leg behind the one before, from the field it leaves
        for (size_t i = 0; i < chain.size(); ++i) {
            const Field& a = board_.fields[size_t(chain[i].from)];
            const LegPoint end = i == 0 ? legPoint(driving_[size_t(p)]) // the point drawn for `from`
                                        : LegPoint{a.x * WorldMap::kTile, a.y * WorldMap::kTile};
            legs.wait(chain[i].from, chain[i].to, end, notBefore(chain[i].since));
        }
        return;
    }
    const uint32_t held = chain.size() == 1 ? notBefore(chain[0].since) : 0;
    // Only a step along a link is driven; any other change (start, flight,
    // Konferenz, a computer turn done at once) puts the vehicle there directly.
    const bool linked = linkedStep(from, field);
    // RECOMP, a network game: a remote step that came before this window's vehicle
    // arrived waits until it has (vehicle_legs.hpp); the vehicle drives every field.
    if (from >= 0 && legs.mustWait(frameClock_, linked, legPoint(at), legPoint(driving_[size_t(p)]), held > first)) {
        legs.wait(from, field, legPoint(driving_[size_t(p)]), held);
    } else if (!linked || (at.x != gameTarget.x && at.y != gameTarget.y)) {
        legs.clear();
        at = gameTarget;
        // seg3:3302 places the flier without repainting PLINFO (seg3:3277-3361): held after
        // Flugzeug's balloon (advanceBalloon, PanelDistance::landed).
        panelDistance_.placed(p, field);
        air_[size_t(p)] = restingAir(game_.cellProperties(f.x, f.y));
        airSet_[size_t(p)] = true;
        if (p == game_.currentPlayer()) centreOnPlayer(); // Tschüss / Flugzeug: seg3:29E7 / 3314
    } else {
        startStep(p, from, field, now, dragoLead_);
    }
}

void GameScreen::driveVehicle(int p, int ticks, Uint32 now) {
    const int field = game_.playerField(p);
    const Field& f = board_.fields[size_t(field)];
    const SDL_Point gameTarget = vehicleTarget(p);
    SDL_Point& at = shown_[size_t(p)];
    int& from = shownField_[size_t(p)];
    VehicleLegs& legs = legs_[size_t(p)];
    if (game_.positionJumps(p) != shownJumps_[size_t(p)]) { // seg2:04AD / 5CDE set the pixel position
        shownJumps_[size_t(p)] = game_.positionJumps(p);
        from = -1;
    }
    if (from != field) {
        registerStep(p, from, field, ticks, now);
        from = field;
    }
    driving_[size_t(p)] = gameTarget;
    if (!airSet_[size_t(p)]) {
        air_[size_t(p)] = restingAir(game_.cellProperties(f.x, f.y));
        airSet_[size_t(p)] = true;
    }
    noteDragoPass(p, 0, at);
    auto sign = [](int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; };
    const bool viewsOn = settings_.value[Settings::Views] != 0;
    // A direction key drives on (DS:A77A when the vehicle waits). Recomp, a network game:
    // when that key came is the owner's presentation timing, so a followed player's
    // vehicle drives on when his window did (ViewPassMessage), not by the key here.
    const bool followed = followSlots_[size_t(p & 7)] && !game_.isComputer(p);
    const ViewPass* passed = followed && viewStop_ ? ownerPassed(viewCell_) : nullptr;
    int base = dragoLead_; // the index of this drive's first pass among Dr. Drago's (dragoPasses_)
    if (viewStop_ && p == game_.currentPlayer() && (followed ? passed != nullptr : arrowHeld_)) {
        viewStop_ = false;
        viewPassed_ = viewCell_;
        if (!followed) viewPasses_.push_back(ViewPass{game_.turnSerial(), viewCell_.x, viewCell_.y, passesSince_});
        // RECOMP, a network game (protocol 23, round mp-net-parity7, F9): the owner drove on in
        // a frame whose passes counted from `since`; learnt of later, the passes of the frames
        // between are driven now, so that the vehicle arrives with the owner's (it arrived one
        // host frame later, 4 px behind, and its panel digit and route arrows changed later).
        // Dr. Drago's passes of this drive: the missed ones come before the frame's own
        // (dragoLead_ passes run again from an earlier state, game_screen_drago.cpp).
        if (passed && frameClock_) {
            const int missed = std::clamp(int(passesSince_ / kVehicleTickMs) - int(passed->since / kVehicleTickMs), 0,
                                          kMaxMissedPasses);
            ticks += missed;
            base -= missed;
        }
    }
    // The absolute drive pass of the loop's pass t (missed passes of a drive-on come first).
    const int64_t firstPass = int64_t(passesSince_ / kVehicleTickMs) + (base - dragoLead_);
    for (int t = 0; t < ticks; ++t) {
        if (viewStop_ && p == game_.currentPlayer()) break; // waiting at the view point
        // RECOMP (round mp-net-parity9): a step held at the drawn arrival until the pass on
        // which the host's drive started it (FieldMark) starts with this pass.
        if (legs.due(legPoint(at), uint32_t(std::max<int64_t>(0, firstPass + t)))) {
            const VehicleLeg leg = legs.take();
            startStep(p, leg.from, leg.to, now, base + t);
        }
        const SDL_Point target = sdlPoint(legs.target(legPoint(gameTarget)));
        const SDL_Point before = at;
        const int dx = sign(target.x - at.x), dy = sign(target.y - at.y);
        int budget = kVehiclePixelsPerTick;
        auto approach = [&](int& v, int goal) {
            const int d = std::clamp(goal - v, -budget, budget);
            v += d;
            budget -= std::abs(d);
        };
        approach(at.x, target.x);
        approach(at.y, target.y);
        const bool moved = at.x != before.x || at.y != before.y;
        if (moved && at.x == target.x && at.y == target.y) {
            const int reached = legs.empty() ? field : legs.front().from;
            labelField_ = reached; // seg2:20CF
            panelDistance_.reached(p, reached); // seg2:1DDE, repainted at seg2:20E8
            queueDragoTrail(p, reached, base + t + 1); // seg2:20C7: the stop on the next pass
        }
        // Plane (seg2:1EB5 / 2866): the cell next in the driving direction decides
        // the take-off, the cell three ahead the landing; the height moves by 2.
        const int cx = before.x / WorldMap::kTile, cy = before.y / WorldMap::kTile;
        const bool stepStart = stepPending_[size_t(p)];
        stepPending_[size_t(p)] = false;
        airTick(air_[size_t(p)], stepStart, game_.cellProperties(cx + dx, cy + dy), moved,
                game_.cellProperties(at.x / WorldMap::kTile + 3 * dx, at.y / WorldMap::kTile + 3 * dy));
        // seg2:239F: every movement tick of the current vehicle keeps it 32 pixels
        // inside the view (seg2:29EB); only a vehicle that moves is checked. The
        // rectangle is the drawn frame, player +0x30..+0x36 written by seg2:1A91:
        // (x - 16, y + 2 - height - 16) and the frame's size (round 131), so a rising
        // plane scrolls the view before it is cut off.
        if (p == game_.currentPlayer() && originSet_ && moved) {
            const int left = at.x - kSpriteShift, top = at.y + 2 - air_[size_t(p)].height - kSpriteShift;
            edgeScroll(origin_, left, top, left + kVehicleWidth, top + kVehicleHeight, viewSize());
        }
        noteDragoPass(p, base + t, at); // seg2:1C6C, then seg2:9F61 sees this position
        // The leg ended: its waiting step starts with the next pass.
        if (legs.due(legPoint(at), uint32_t(std::max<int64_t>(0, firstPass + t + 1)))) {
            const VehicleLeg leg = legs.take();
            startStep(p, leg.from, leg.to, now, base + t + 1);
            continue;
        }
        // seg2:1DE2 / 1E35: a view point cell (bit 0x10) stops a human's vehicle with
        // [Setup] Views like a field unless the cell ahead in the driving direction
        // (DS:A77A) has the properties exactly 0x20 (seg2:1E2D); computers drive on.
        const SDL_Point cell{at.x / WorldMap::kTile, at.y / WorldMap::kTile};
        if (moved && viewsOn && p == game_.currentPlayer() && !game_.isComputer(p) && at.x % WorldMap::kTile == 0
            && at.y % WorldMap::kTile == 0 && (at.x != target.x || at.y != target.y)
            && (game_.cellProperties(cell.x, cell.y) & TileProperties::kViewPoint)
            && (cell.x != viewPassed_.x || cell.y != viewPassed_.y)) {
            const int ddx = (at.x > before.x) - (at.x < before.x), ddy = (at.y > before.y) - (at.y < before.y);
            if (game_.cellProperties(cell.x + ddx, cell.y + ddy) == 0x20) {
                viewPassed_ = cell;
            } else {
                viewStop_ = true;
                viewCell_ = cell;
                break;
            }
        }
    }
}

} // namespace dtvr
