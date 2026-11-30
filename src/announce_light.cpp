// SPDX-License-Identifier: GPL-3.0-only
#include "announce_light.hpp"

namespace dtvr {

void AnnouncementLight::reset(int start, int reached, uint16_t mask, uint32_t seed) {
    start_ = start;
    current_ = reached;
    light_ = -1;
    mask_ = mask;
    jumps_ = wait_ = 0;
    rng_.setState(seed);
}

bool AnnouncementLight::pass(const Board& board, const std::vector<PlayerSlot>& players) {
    if (jumps_ == 0) return false; // seg7:3D35: only while [bp-6] != 0
    ++wait_;                       // seg7:3D3D
    if (!((wait_ > 3 && jumps_ < 20) || (jumps_ >= 20 && jumps_ - 16 < wait_))) return false;
    wait_ = 0;
    ++jumps_;
    const int next = chooseDestination(board, players, start_, current_, mask_, rng_); // seg7:3D75
    if (next < 0) return false;
    current_ = light_ = next; // seg7:3D7D: DS:A10D; 3D84: the light record on that field
    return true;
}

} // namespace dtvr
