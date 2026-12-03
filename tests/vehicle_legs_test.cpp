// SPDX-License-Identifier: GPL-3.0-only
// Tests for the steps that wait for the drawn vehicle's arrival in a network game
// (vehicle_legs.hpp, tester finding F1 of round mp-net-hotseat3).
#include "vehicle_legs.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    const LegPoint p240{100, 50}, p239{120, 50}, p256{120, 80};
    VehicleLegs legs;
    // Locally nothing waits: rally.exe takes a step only on arrival (seg2:1C37 / 20CF).
    CHECK(!legs.mustWait(false, true, LegPoint{110, 50}, p239));
    // Arrived: the step starts at once, as in hotseat.
    CHECK(!legs.mustWait(true, true, p239, p239));
    // Not along a link (flight, Konferenz, a jump): never a leg, the vehicle is placed.
    CHECK(!legs.mustWait(true, false, LegPoint{110, 50}, p239));
    // The host's vehicle is still between 240 and 239 when the owner's step 239->256 comes.
    const LegPoint between{110, 50};
    CHECK(legs.mustWait(true, true, between, p239));
    legs.wait(239, 256, p239);
    CHECK(legs.size() == 1 && legs.target(p256) == p239); // the leg to 239 is driven first
    CHECK(!legs.arrived(between));
    // A further step while one waits waits behind it, whatever the drawn position.
    CHECK(legs.mustWait(true, true, p239, p256));
    legs.wait(256, 255, p256);
    CHECK(legs.arrived(p239));
    VehicleLeg leg = legs.take();
    CHECK(leg.from == 239 && leg.to == 256 && leg.end == p239);
    CHECK(legs.target(LegPoint{140, 80}) == p256); // then the leg to 256
    CHECK(legs.arrived(p256));
    leg = legs.take();
    CHECK(leg.from == 256 && leg.to == 255);
    CHECK(legs.empty() && legs.target(LegPoint{140, 80}) == (LegPoint{140, 80})); // the game's target
    CHECK(legs.take().from == -1); // nothing left
    legs.wait(240, 239, p240);
    legs.clear();
    CHECK(legs.empty() && !legs.arrived(p240));
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
