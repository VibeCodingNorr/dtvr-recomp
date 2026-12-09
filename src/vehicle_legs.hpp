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

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace dtvr {

struct LegPoint {
    int x = 0, y = 0;
    bool operator==(const LegPoint& o) const { return x == o.x && y == o.y; }
    bool operator!=(const LegPoint& o) const { return !(*this == o); }
};

// A step from field `from` to `to` that starts when the drawn vehicle has reached `end`
// (the point it drove to for `from`), not before the absolute drive pass `notBefore`.
struct VehicleLeg {
    int from = -1, to = -1;
    LegPoint end;
    uint32_t notBefore = 0;
};

// RECOMP (round mp-net-parity9): the players' fields of a state a network client took and the
// host frame time (presentation ms) from which the host's drive saw it: a state of a host
// frame's first part from the frame before's time (the host's drive of that frame), one of
// its input part from the frame's own (the next frame's drive). NetClientSession records one
// per mirror; a client that took several host frames at once (catchUp) learns from them when
// each step started at the host.
struct FieldMark {
    uint32_t since = 0;
    std::array<int, 8> fields{};
};
struct FieldStep {
    int from = -1, to = -1;
    uint32_t since = 0;
};
// The steps of `player` that lead from `from` to `to` through the marks (in order), each with
// the time of the first mark that shows it, after the last mark that still shows `from`;
// empty when the marks do not lead there.
std::vector<FieldStep> fieldSteps(const std::vector<FieldMark>& marks, int player, int from, int to);

class VehicleLegs {
public:
    // The game's field changed along a link while the drawn vehicle at `at` has not yet
    // reached `driving`, the point of the leg it drives (the field it drives to, as last
    // drawn): true when the step must wait (a network game only; locally the step is taken
    // on arrival, and any other change keeps its own handling).
    // `held`: the step may not start yet at this frame's first pass (FieldMark).
    bool mustWait(bool network, bool linked, LegPoint at, LegPoint driving, bool held = false) const {
        return network && linked && (!legs_.empty() || at != driving || held);
    }
    void wait(int from, int to, LegPoint end, uint32_t notBefore = 0) {
        legs_.push_back(VehicleLeg{from, to, end, notBefore});
    }
    // The point the vehicle drives to now: the front leg's end, else the game's target.
    LegPoint target(LegPoint game) const { return legs_.empty() ? game : legs_.front().end; }
    bool empty() const { return legs_.empty(); }
    const VehicleLeg& front() const { return legs_.front(); } // not empty
    size_t size() const { return legs_.size(); }
    // The vehicle stands on `at`: the front leg's step starts when that is its end.
    bool arrived(LegPoint at) const { return !legs_.empty() && legs_.front().end == at; }
    // ... and may start with the absolute drive pass `pass`.
    bool due(LegPoint at, uint32_t pass) const { return arrived(at) && legs_.front().notBefore <= pass; }
    VehicleLeg take();
    void clear() { legs_.clear(); }

private:
    std::deque<VehicleLeg> legs_;
};

} // namespace dtvr
