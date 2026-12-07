// SPDX-License-Identifier: GPL-3.0-only
// Vehicle frame animation of seg2:16C1 (countdown +0x1E, frame +0x2C).
#include "vehicle_anim.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Direct simulation of the original loop: draw, then count down / advance.
static int simulate(int passes, int countdown = 0, int frame = 0) {
    int drawn = 0;
    for (int p = 0; p <= passes; ++p) {
        drawn = frame;
        const int old = countdown--;
        if (old < 0) { countdown = 4; frame = (frame + 1) % 4; }
    }
    return drawn;
}

int main() {
    for (int n = 0; n < 200; ++n) CHECK(vehicleFrame(uint32_t(n)) == simulate(n));
    CHECK(vehicleFrame(0) == 0 && vehicleFrame(1) == 0 && vehicleFrame(2) == 1 && vehicleFrame(7) == 1 && vehicleFrame(8) == 2);
    CHECK(vehicleFrame(20) == 0); // four frames of six passes after the first two
    // The same animation keeps its phase; another one restarts at frame 0.
    VehicleAnimation a;
    CHECK(a.key() == -1);
    a.select(VehicleAnimation::key(2, 3), 100);
    // The balloon keeps the carried vehicle's animation (+0x20) by this key; facing = key % 8.
    CHECK(a.key() == VehicleAnimation::key(2, 3) && a.key() % 8 == 3);
    CHECK(a.frame(110) == vehicleFrame(10));
    a.select(VehicleAnimation::key(2, 3), 105);
    CHECK(a.frame(110) == vehicleFrame(10));
    a.select(VehicleAnimation::key(1, 3), 108);
    CHECK(a.frame(108) == 0 && a.frame(110) == 1);

    // Countdown +0x1E set to 4 - slot at the Master-Rallye start (seg2:5E7D): the
    // frame phase differs per vehicle; negative values advance on the next pass.
    for (int slot = 0; slot < 8; ++slot)
        for (int n = 0; n < 100; ++n) CHECK(vehicleFrame(uint32_t(n), 4, 4, 4 - slot) == simulate(n, 4 - slot));
    VehicleAnimation m;
    m.select(VehicleAnimation::key(2, 1), 0);
    const int before = m.frame(9); // frame +0x2C when seg2:5067 writes +0x20 directly
    m.rephase(VehicleAnimation::key(2, 4), 9, 4 - 6);
    CHECK(m.key() == VehicleAnimation::key(2, 4) && m.frame(9) == before);
    for (int n = 0; n < 40; ++n) CHECK(m.frame(9 + uint32_t(n)) == simulate(n, -2, before));
    m.select(VehicleAnimation::key(2, 4), 30); // the same animation: the phase runs on
    CHECK(m.frame(30) == simulate(21, -2, before));
    m.select(VehicleAnimation::key(1, 4), 31); // a step (seg2:2B30): frame and countdown 0
    CHECK(m.frame(31) == 0 && m.frame(33) == 1);

    // RECOMP (protocol 19): a client that selected the same animation three passes before the
    // host takes the host's state and draws the host's frames from then on.
    VehicleAnimation hostAnim, clientAnim;
    hostAnim.select(VehicleAnimation::key(2, 3), 1686);
    clientAnim.select(VehicleAnimation::key(2, 3), 1683);
    int differing = 0;
    for (uint32_t pass = 1686; pass < 1720; ++pass) differing += clientAnim.frame(pass) != hostAnim.frame(pass);
    CHECK(differing > 0);
    CHECK(hostAnim.state().valid() && clientAnim.state() != hostAnim.state());
    clientAnim.adopt(hostAnim.state());
    CHECK(clientAnim.state() == hostAnim.state());
    for (uint32_t pass = 1686; pass < 1800; ++pass) CHECK(clientAnim.frame(pass) == hostAnim.frame(pass));
    VehicleAnimState beyond;
    beyond.key = VehicleAnimState::kMaxKey + 1;
    CHECK(VehicleAnimation{}.state().valid() && !beyond.valid());

    // seg2:16C1: from the slot before the current player downwards, the current one last.
    const std::array<int, 8> order = vehicleDrawOrder(2);
    CHECK(order[0] == 1 && order[1] == 0 && order[2] == 7 && order[6] == 3 && order[7] == 2);
    CHECK(vehicleDrawOrder(0)[0] == 7 && vehicleDrawOrder(0)[7] == 0);

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("vehicle_anim_test: OK");
    return failures != 0;
}
