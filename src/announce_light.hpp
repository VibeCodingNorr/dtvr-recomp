// SPDX-License-Identifier: GPL-3.0-only
// The light of the destination announcement seg7:372F (round stage-light): after the
// lever reaches frame 9 it jumps over the map's towns until the destination is shown.
// No SDL. Evidence in docs/formats.md "Stage announcement light".
#pragma once

#include "board.hpp"
#include "rules.hpp"

#include <cstdint>
#include <vector>

namespace dtvr {

class AnnouncementLight {
public:
    // start: DS:A10B (the old stage start; London at the game start), reached: DS:A10D
    // when the announcement begins (the reached town; London at the game start), mask:
    // DS:A10F. seed: the presentation generator (see docs: the jumps' count depends on
    // the voice's playback and on keys, so they do not draw from the game's numbers).
    void reset(int start, int reached, uint16_t mask, uint32_t seed);
    // seg7:3CFA: the lever's frame 9 arms the counter ([bp-6] = 1, [bp-8] = 0); no light yet.
    void arm() { jumps_ = 1; wait_ = 0; }
    bool armed() const { return jumps_ > 0; }
    // One pass of the loop seg7:3D35..3E0C: true when the light jumped. A jump comes when
    // ([bp-8] > 3 and [bp-6] < 20) or ([bp-6] >= 20 and [bp-6] - 16 < [bp-8]); it calls
    // seg5:1E2C(DS:A10B, DS:A10D) (seg7:3D75) and puts the light there (DS:A10D, 3D7D / 3D84),
    // so it is never an East town while the mask is set, never the old stage start and
    // never the town under the light before.
    bool pass(const Board& board, const std::vector<PlayerSlot>& players);
    // seg7:3F43 / 45E7: the destination drawn first ([bp-0x38]) takes the light.
    void settle(int destination) { light_ = destination; current_ = destination; jumps_ = 0; }
    int light() const { return light_; } // -1: no light shown yet
    int jumps() const { return jumps_; }

private:
    int start_ = -1, current_ = -1, light_ = -1;
    uint16_t mask_ = 0;
    int jumps_ = 0, wait_ = 0; // [bp-6] / [bp-8]
    MsRandom rng_;
};

} // namespace dtvr
