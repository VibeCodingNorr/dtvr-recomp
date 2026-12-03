// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game, round mp-net-vehicle-drive): the steps a drawn vehicle still has to
// drive before the game's field. rally.exe takes a step only when the drawn vehicle has
// reached its field (the drive seg2:1C37 runs the step, the arrival seg2:20CF ends it), so a
// window there never sees the field change while the vehicle is still on its way. In a
// network game the owner's window takes his steps at his arrival; the host applies a remote
// step when it comes, which can be before the host's drawn vehicle has arrived (tester
// finding F1, round mp-net-hotseat3). Such a step waits here: the vehicle first finishes the
// leg it drives and then starts the step, so every window drives every field. Presentation
// only: the game state and its random numbers are untouched. No SDL.
#pragma once

#include <cstddef>
#include <deque>

namespace dtvr {

struct LegPoint {
    int x = 0, y = 0;
    bool operator==(const LegPoint& o) const { return x == o.x && y == o.y; }
    bool operator!=(const LegPoint& o) const { return !(*this == o); }
};

// A step from field `from` to `to` that starts when the drawn vehicle has reached `end`
// (the point it drove to for `from`).
struct VehicleLeg {
    int from = -1, to = -1;
    LegPoint end;
};

class VehicleLegs {
public:
    // The game's field changed along a link while the drawn vehicle at `at` has not yet
    // reached `driving`, the point of the leg it drives (the field it drives to, as last
    // drawn): true when the step must wait (a network game only; locally the step is taken
    // on arrival, and any other change keeps its own handling).
    bool mustWait(bool network, bool linked, LegPoint at, LegPoint driving) const {
        return network && linked && (!legs_.empty() || at != driving);
    }
    void wait(int from, int to, LegPoint end) { legs_.push_back(VehicleLeg{from, to, end}); }
    // The point the vehicle drives to now: the front leg's end, else the game's target.
    LegPoint target(LegPoint game) const { return legs_.empty() ? game : legs_.front().end; }
    bool empty() const { return legs_.empty(); }
    const VehicleLeg& front() const { return legs_.front(); } // not empty
    size_t size() const { return legs_.size(); }
    // The vehicle stands on `at`: the front leg's step starts when that is its end.
    bool arrived(LegPoint at) const { return !legs_.empty() && legs_.front().end == at; }
    VehicleLeg take();
    void clear() { legs_.clear(); }

private:
    std::deque<VehicleLeg> legs_;
};

} // namespace dtvr
