// SPDX-License-Identifier: GPL-3.0-only
// The route arrows beside the resting vehicle (seg2:482C / 4AD8): when the current
// player's vehicle stops on a field rally.exe shows, for every link of that field
// whose distance to the destination (the table DS:22) is smaller, an arrow of
// assorted.sbs (PR0..PR3) next to the vehicle; on the destination all four point at
// it. No SDL. Evidence in docs/formats.md "Route arrows".
#pragma once

#include "board.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace dtvr {

struct RouteArrows {
    // Slots DS:A074 + 13k: k = 0 up, 1 right, 2 down, 3 left (the link order of a field).
    std::array<bool, 4> shown{};
    bool any() const { return shown[0] || shown[1] || shown[2] || shown[3]; }
    bool all() const { return shown[0] && shown[1] && shown[2] && shown[3]; }
};

// seg2:482C: distance 0 (the destination) shows all four; otherwise each link k
// (field +2 + 2k, not 0xFFFF) whose distance is below the field's (unsigned compare,
// so 0xFFFF never is). A field outside the table shows none.
RouteArrows routeArrows(const Board& board, const std::vector<uint16_t>& distances, int field);

// seg2:4AD8: the sprite of slot k. All four shown outside Umfeld (DS:169C = 0) take the
// table DS:1B4A (PR2, PR3, PR0, PR1: pointing at the vehicle), else DS:1B2A (PR0..PR3).
const char* routeArrowSprite(int slot, const RouteArrows& arrows, bool surroundings);

struct ArrowOffset { int x = 0, y = 0; };
// Sprite list position of slot k relative to the vehicle's (+0x16, +0x18 - +0x2E):
// (+13, +13) (seg2:4888 / 48C7) and seg2:49CB: up (0, -0x26), right (+0x20, -6),
// down (0, +0x1A), left (-0x20, -6).
ArrowOffset routeArrowOffset(int slot);

} // namespace dtvr
