// SPDX-License-Identifier: GPL-3.0-only
#include "vehicle_legs.hpp"

namespace dtvr {

VehicleLeg VehicleLegs::take() {
    if (legs_.empty()) return VehicleLeg{};
    const VehicleLeg leg = legs_.front();
    legs_.pop_front();
    return leg;
}

} // namespace dtvr
