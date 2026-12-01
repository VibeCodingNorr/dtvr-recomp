// SPDX-License-Identifier: GPL-3.0-only
#include "vehicle_anim.hpp"

namespace dtvr {

std::array<int, 8> vehicleDrawOrder(int current) {
    std::array<int, 8> order{};
    int slot = current < 0 || current > 7 ? 0 : current;
    for (int& p : order) {
        slot = slot == 0 ? 7 : slot - 1; // seg2:1A0F
        p = slot;
    }
    return order;
}

int vehicleFrame(uint32_t passes, int frames, int delay, int countdown) {
    if (frames <= 0) return 0;
    // The frame drawn on a pass is counted afterwards: a countdown c reaches a negative
    // old value on pass c + 1 (any negative c on pass 0), which reloads the delay and
    // advances; from then on every delay + 2 passes (delay .. -1).
    const uint32_t first = uint32_t(countdown < 0 ? 0 : countdown + 1);
    if (passes <= first) return 0;
    const uint32_t advances = (passes - first - 1) / uint32_t(delay + 2) + 1;
    return int(advances % uint32_t(frames));
}

} // namespace dtvr
