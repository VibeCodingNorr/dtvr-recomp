// SPDX-License-Identifier: GPL-3.0-only
// The balloon that carries a player away (no SDL): seg3:28ED, shared by Tschüss (DS:2EAE
// = 0, the chosen target) and Flugzeug (DS:2EAE = 1 at seg3:326C, the current player).
// After zooming in (seg6:2E54(2)) and centring on the player (seg2:3216 -> seg6:3064),
// random(3) (seg3:2A0A, 0..3) picks where the balloon (assorted.sbs frame "Ballon",
// seg3:2947) enters; it approaches until its basket point (x + 0x11, y + 0x5A) is within
// 6 pixels of the vehicle on both axes, then the vehicle is carried (player +0x40 |= 0x10,
// seg3:2B88) and both fly in one fixed direction towards the hidden field until the
// balloon's rectangle has left the view (seg2:4766). Then seg2:04AD sets the player
// down there. One frame per 20 ms (seg6:0CDF(20)); no film, sound or message.
// Positions are world pixels like the vehicles' +0x16 / +0x18. Evidence in
// docs/formats.md "Tschüss balloon".
#pragma once

namespace dtvr {

// The view in world pixels after the zoom and the centring: DS:956A / 9568 × 16 and
// DS:94DE − 94DA / 94E0 − 94DC.
struct CarryView {
    int left = 0, top = 0, width = 0, height = 0;
};

// seg2:4766: the rectangle (left, top, right, bottom) meets the view inflated by 5
// (USER.INFLATERECT, seg2:42A4 compares inclusively).
bool carryRectInView(int left, int top, int right, int bottom, const CarryView& view);

class CarryFlight {
public:
    enum class Phase { Idle, Approach, Away, Done };
    static constexpr int kBasketX = 0x11, kBasketY = 0x5A; // seg3:2AF2 / 2AF9

    // seg3:2985-2A34: the start point `corner` (0 top, 1 right, 2 bottom, 3 left).
    void start(int corner, const CarryView& view, int destCellX, int destCellY);
    // One frame after it was drawn: seg3:2AB6-2B77 while approaching (the vehicle at
    // vehicleX / vehicleY − lift, +0x2E), seg3:2C28-2CB1 while flying away (the vehicle
    // moves with the balloon).
    void frame(int& vehicleX, int& vehicleY, int lift);
    void finish() { phase_ = Phase::Idle; }

    Phase phase() const { return phase_; }
    bool active() const { return phase_ == Phase::Approach || phase_ == Phase::Away; }
    bool carried() const { return phase_ == Phase::Away; } // player +0x40 bit 0x10
    int x() const { return x_; }
    int y() const { return y_; }
    int direction() const { return dir_; }

private:
    Phase phase_ = Phase::Idle;
    int x_ = 0, y_ = 0;
    int dir_ = 0; // the flight's direction (seg2:ADAB at seg3:2B9E)
    int destX_ = 0, destY_ = 0;
    CarryView view_;
};

} // namespace dtvr
