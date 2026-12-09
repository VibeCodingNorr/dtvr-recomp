// SPDX-License-Identifier: GPL-3.0-only
// Developer aid (recomp, --shot-every): the presentation stamp of a screenshot. It lists what
// moves on the screen by its own clock — the vehicles' drawn positions, the view, the water
// cycle's phase, the presentation clocks, the slot window, an event scene, Dr. Drago — so that
// two machines' pictures of the same instant can be compared item by item: a picture
// difference whose items differ is sampling (one window drew a moment earlier), one whose
// items agree is a real difference (docs/architecture.md "Measuring a network game").
#include "game_screen.hpp"
#include "scene.hpp"
#include "vehicle_anim.hpp"

#include <sstream>

namespace dtvr {

std::string GameScreen::presentationStamp(Uint32 realNow) const {
    std::ostringstream o;
    const int cur = game_.currentPlayer();
    o << "view=" << origin_.x << "," << origin_.y << "," << (cur >= 0 && zoom_[size_t(cur)]) << "\n";
    o << "cycle=" << (game_.colorcycle() ? int(cycleNow() / 50 % 10) : 0) << "\n";
    o << "vehtick=" << clock_.now() / kVehicleTickMs << "\n";
    o << "animtick=" << animClock_.now() / kVehicleTickMs << "\n";
    for (int p = 0; p < kPlayerSlots; ++p) {
        if (!game_.players()[size_t(p)].status) continue;
        o << "veh" << p << "=" << shownField_[size_t(p)] << "," << shown_[size_t(p)].x << "," << shown_[size_t(p)].y
          << "," << air_[size_t(p)].height << "\n";
        const VehicleAnimState a = anim_[size_t(p)].state(); // the frame phase (round mp-net-parity3)
        o << "anim" << p << "=" << a.key << "," << a.start << "," << a.base << "," << a.countdown << ","
          << anim_[size_t(p)].frame(animClock_.now() / kVehicleTickMs) << "\n";
    }
    const Uint32 slotNow = clock_.now();
    o << "slot=" << slot_.active(slotNow);
    if (slot_.active(slotNow)) o << "," << slot_.timing().passAt(slotNow) << "," << slot_.timing().slideOffset(slotNow);
    o << "\n";
    o << "scene=" << (eventSceneActive(animClock_.now()) ? int((animClock_.now() - sceneStart_) / kSceneStepMs) : -1) << "\n";
    o << "drago=" << dragoVehicle_.placed() << "," << dragoVehicle_.x() << "," << dragoVehicle_.y() << ","
      << dragoVehicle_.travelling() << "\n";
    const DragoAnimState d = dragoVehicle_.animState(); // his frames (round mp-net-parity11)
    o << "dragopose=" << d.mainRecord << "," << d.mainFrame << "," << d.mainCountdown << "," << d.secondRecord << ","
      << d.secondFrame << "," << d.secondCountdown << "\n";
    o << "message=" << (messages_.open() && messages_.front() ? messages_.front()->seq : -1) << "\n";
    o << "wipe=" << seasonWipe_.active(realNow) << "\n";
    o << "balloon=" << balloon_.active() << "\n";
    o << "finish=" << (finish_.active() ? finish_.passes() : -1) << "\n"; // the shows' passes (round mp-net-parity3)
    o << "victory=" << (victory_.active() ? victory_.progress().passes : -1) << "\n";
    return o.str();
}

} // namespace dtvr
