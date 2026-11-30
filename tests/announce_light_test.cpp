// SPDX-License-Identifier: GPL-3.0-only
// The announcement's light (seg7:3CFA / 3D35..3D84, round stage-light): armed at the
// lever's frame 9 without a light, the first jump on the 4th pass counting the arming
// one, then every 4th pass up to the 20th jump; each jump is seg5:1E2C(DS:A10B, DS:A10D):
// never a town with the masked flag, never the old stage start, never the previous light.
#include "announce_light.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // 12 towns (kind 6); fields 8..11 are East towns (flagset 0x4000).
    Board board;
    board.fields.resize(12);
    for (int i = 0; i < 12; ++i) {
        board.fields[size_t(i)].kind = 6;
        if (i >= 8) board.fields[size_t(i)].flags = 0x4000;
    }
    std::vector<PlayerSlot> players(kPlayerSlots); // nobody in play: the occupied test never hits

    for (uint32_t seed = 1; seed < 200; ++seed) {
        AnnouncementLight light;
        const int start = int(seed % 8), reached = int((seed + 3) % 8);
        light.reset(start, reached, 0x4000, seed * 7919u + 1u);
        CHECK(!light.armed() && light.light() == -1 && !light.pass(board, players)); // nothing before the lever
        light.arm();
        CHECK(light.light() == -1); // seg7:3CFA shows no light
        // The arming pass and the two after it show none; the third after it jumps.
        CHECK(!light.pass(board, players) && !light.pass(board, players) && !light.pass(board, players));
        CHECK(light.light() == -1);
        int previous = reached, passes = 0, jumps = 0;
        while (jumps < 30 && passes < 2000) {
            ++passes;
            if (!light.pass(board, players)) continue;
            ++jumps;
            const int l = light.light();
            CHECK(l >= 0 && l < 8);          // no East town while the mask is set
            CHECK(l != start && l != previous); // never A10B, never the light before (A10D)
            previous = l;
        }
        CHECK(jumps == 30);
        light.settle(5);
        CHECK(light.light() == 5 && !light.armed());
    }
    // Every 4th pass up to the 20th jump ([bp-6] < 20), then one pass more each time.
    {
        AnnouncementLight light;
        light.reset(0, 1, 0, 42);
        light.arm();
        std::vector<int> at;
        for (int p = 0; p < 200 && at.size() < 23; ++p)
            if (light.pass(board, players)) at.push_back(p);
        CHECK(at.size() == 23 && at[0] == 3 && at[1] == 7 && at[18] == 75); // jumps 2..19: every 4 passes
        CHECK(at[19] - at[18] == 5 && at[20] - at[19] == 6 && at[21] - at[20] == 7); // [bp-6] - 16 < [bp-8]
    }
    // Without the mask the East towns can light up too.
    {
        AnnouncementLight light;
        light.reset(0, 1, 0, 7);
        light.arm();
        bool east = false;
        for (int p = 0; p < 4000; ++p)
            if (light.pass(board, players) && light.light() >= 8) east = true;
        CHECK(east);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
