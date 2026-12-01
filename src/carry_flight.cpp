// SPDX-License-Identifier: GPL-3.0-only
#include "carry_flight.hpp"

#include "drago_vehicle.hpp"

#include <cstdlib>

namespace dtvr {

namespace {
// [bp-0x56] / [bp-0x68] by direction 0..8 (seg3:2901-293D): two pixels per axis.
constexpr int kStepX[9] = {0, 0, 2, 2, 2, 0, -2, -2, -2};
constexpr int kStepY[9] = {0, -2, -2, 0, 2, 2, 2, 0, -2};
constexpr int kNear = 6; // seg3:2B38 / 2B4B

int dirIndex(int d) { return d >= 0 && d < 9 ? d : 0; }
} // namespace

bool carryRectInView(int left, int top, int right, int bottom, const CarryView& view) {
    const int vl = view.left - 5, vt = view.top - 5; // seg2:47AF InflateRect(5, 5)
    const int vr = view.left + view.width + 5, vb = view.top + view.height + 5;
    return vr >= left && top <= vb && right >= vl && vt <= bottom; // seg2:42B4-4310
}

void CarryFlight::start(int corner, const CarryView& view, int destCellX, int destCellY) {
    // Half sizes with cwd / sub / sar (seg3:2999-29AC): rounded towards zero.
    const int halfW = view.width / 2, halfH = view.height / 2;
    const int xs[4] = {halfW, view.width + 100, halfW, -100}; // [bp-0x3C .. -0x36]
    const int ys[4] = {-100, halfH, view.height + 100, halfH}; // [bp-0x44 .. -0x3E]
    const int c = corner >= 0 && corner < 4 ? corner : 0;
    x_ = view.left + xs[c]; // seg3:2A1A-2A34: plus DS:956A / 9568 × 16
    y_ = view.top + ys[c];
    destX_ = destCellX * 16;
    destY_ = destCellY * 16;
    view_ = view;
    dir_ = 0;
    phase_ = Phase::Approach;
}

void CarryFlight::frame(int& vehicleX, int& vehicleY, int lift) {
    if (phase_ == Phase::Approach) {
        const int vy = vehicleY - lift;                                       // seg3:2AE8
        const int d = dirIndex(dragoDirection(vehicleX, vy, x_ + kBasketX, y_ + kBasketY)); // seg2:AE77
        const int dx = std::abs(x_ - vehicleX + kBasketX), dy = std::abs(y_ - vy + kBasketY);
        if (dx >= kNear) x_ += kStepX[d];
        if (dy >= kNear) y_ += kStepY[d];
        if (dx < kNear && dy < kNear) { // seg3:2B6E: picked up
            // seg2:ADAB(field, x + 0x11, y + 0x5A): one direction for the whole flight.
            dir_ = dirIndex(dragoDirection(destX_, destY_, x_ + kBasketX, y_ + kBasketY));
            // The field lies out of the view (seg2:47D2), so the direction is never 0;
            // with 0 rally.exe would loop for ever, the recomp ends the flight instead.
            phase_ = dir_ ? Phase::Away : Phase::Done;
        }
        return;
    }
    if (phase_ != Phase::Away) return;
    x_ += kStepX[dir_]; // seg3:2C28-2C6C: the balloon and the vehicle
    y_ += kStepY[dir_];
    vehicleX += kStepX[dir_];
    vehicleY += kStepY[dir_];
    if (!carryRectInView(x_ - 5, y_ - 5, x_ + 0x50, y_ + 0xA8, view_)) phase_ = Phase::Done; // seg3:2C70-2CA8
}

} // namespace dtvr
