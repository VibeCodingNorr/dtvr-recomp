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
    // Round mp-net-parity9: a step held until the host's drive started it.
    legs.wait(240, 239, p240, 5251);
    CHECK(legs.mustWait(true, true, p240, p240, true)); // standing, but the step comes later
    CHECK(legs.arrived(p240) && !legs.due(p240, 5250) && legs.due(p240, 5251) && legs.due(p240, 5300));
    CHECK(!legs.due(between, 5300));
    CHECK(legs.take().notBefore == 5251);
    // The marks of the states taken at once: each step from the first mark that shows it.
    auto mark = [](uint32_t since, int f1) { FieldMark m; m.since = since; m.fields.fill(-1); m.fields[1] = f1; return m; };
    const std::vector<FieldMark> marks{mark(100, 253), mark(120, 254), mark(140, 254), mark(160, 255)};
    auto steps = fieldSteps(marks, 1, 253, 255);
    CHECK(steps.size() == 2 && steps[0].from == 253 && steps[0].to == 254 && steps[0].since == 120
          && steps[1].from == 254 && steps[1].to == 255 && steps[1].since == 160);
    CHECK(fieldSteps(marks, 1, 253, 256).empty()); // they do not lead there: no steps
    CHECK(fieldSteps(marks, 1, 255, 255).empty());
    CHECK(fieldSteps({}, 1, 253, 254).empty());
    CHECK(fieldSteps(marks, 8, 253, 255).empty() && fieldSteps(marks, -1, 253, 255).empty());
    steps = fieldSteps(marks, 1, 254, 255); // a window that had seen 254 already
    CHECK(steps.size() == 1 && steps[0].from == 254 && steps[0].to == 255 && steps[0].since == 160);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
