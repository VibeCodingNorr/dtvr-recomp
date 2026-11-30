// SPDX-License-Identifier: GPL-3.0-only
#include "route_arrows.hpp"

namespace dtvr {

RouteArrows routeArrows(const Board& board, const std::vector<uint16_t>& distances, int field) {
    RouteArrows arrows;
    if (field < 0 || size_t(field) >= board.fields.size() || size_t(field) >= distances.size()) return arrows;
    const uint16_t own = distances[size_t(field)]; // seg2:4846
    if (own == 0) {                                // seg2:4850: on the destination
        arrows.shown.fill(true);
        return arrows;
    }
    const Field& f = board.fields[size_t(field)];
    for (size_t k = 0; k < 4; ++k) { // seg2:48ED-49BF
        const int16_t next = f.next[k];
        if (next == Field::kNone || next < 0 || size_t(next) >= distances.size()) continue;
        if (distances[size_t(next)] < own) arrows.shown[k] = true; // seg2:4939 jb
    }
    return arrows;
}

const char* routeArrowSprite(int slot, const RouteArrows& arrows, bool surroundings) {
    static const char* const kOut[4] = {"PR0", "PR1", "PR2", "PR3"};    // DS:1B2A..1B42
    static const char* const kInward[4] = {"PR2", "PR3", "PR0", "PR1"}; // DS:1B4A..1B62
    if (slot < 0 || slot > 3) return "";
    return arrows.all() && !surroundings ? kInward[slot] : kOut[slot]; // seg2:4B56-4B7F
}

ArrowOffset routeArrowOffset(int slot) {
    static constexpr ArrowOffset kStep[4] = {{0, -0x26}, {0x20, -6}, {0, 0x1A}, {-0x20, -6}};
    if (slot < 0 || slot > 3) return {13, 13};
    return {13 + kStep[slot].x, 13 + kStep[slot].y};
}

} // namespace dtvr
