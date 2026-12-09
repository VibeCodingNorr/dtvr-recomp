// SPDX-License-Identifier: GPL-3.0-only
#include "vehicle_legs.hpp"

namespace dtvr {

VehicleLeg VehicleLegs::take() {
    if (legs_.empty()) return VehicleLeg{};
    const VehicleLeg leg = legs_.front();
    legs_.pop_front();
    return leg;
}

std::vector<FieldStep> fieldSteps(const std::vector<FieldMark>& marks, int player, int from, int to) {
    std::vector<FieldStep> steps;
    if (player < 0 || player >= 8) return steps;
    // From the last mark that still shows `from` (older states the window has seen already).
    size_t begin = 0;
    for (size_t i = 0; i < marks.size(); ++i)
        if (marks[i].fields[size_t(player)] == from) begin = i + 1;
    int last = from;
    for (size_t i = begin; i < marks.size(); ++i) {
        const int f = marks[i].fields[size_t(player)];
        if (f == last) continue;
        steps.push_back(FieldStep{last, f, marks[i].since});
        last = f;
    }
    if (last != to) steps.clear();
    return steps;
}

} // namespace dtvr
