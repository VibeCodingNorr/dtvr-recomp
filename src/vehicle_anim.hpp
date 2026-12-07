// SPDX-License-Identifier: GPL-3.0-only
// The vehicles' frame animation (round 124). Every idle pass of the game (seg2:1C37,
// 20 ms) calls seg2:4F7D -> seg2:16C1, which draws every vehicle in play with frame
// +0x2C of its animation +0x20 and then counts +0x1E down: when the old value was
// negative it reloads the definition's delay (4) and advances the frame (four
// frames, seg2:1941-19BD). The animation is set at the start (seg2:5142: mode 2, or
// mode 0 at sea), when a step starts (seg2:1EC0: mode 1, mode 0 on a sea route) and
// at the arrival (seg2:2101: mode 2); mode 2 uses the same frames ?up1-4 ... as mode 1
// (table DS:1994), so standing cars animate too. seg2:2B30 resets frame and countdown
// only when the animation changes. No SDL. Evidence in docs/formats.md "Vehicles".
#pragma once

#include <array>
#include <cstdint>

namespace dtvr {

// Frame index (0-based) drawn `passes` idle passes after the animation was set, from
// frame 0 with the countdown +0x1E at `countdown` (0 after seg2:2B30).
int vehicleFrame(uint32_t passes, int frames = 4, int delay = 4, int countdown = 0);

// seg2:16C1 enters the vehicles into the sprite list starting with the slot before the
// current player DS:94E2 (seg2:1A0F: slot - 1, below 0 back to 7) and walks down eight
// slots (seg2:16F0 / 19C6), so the current player's vehicle comes last. seg2:3D9C takes
// the first free entry of the list, which seg2:3EB0 empties after every pass (4223 ff.)
// and draws in index order (414F ff.): later entries are drawn over earlier ones.
std::array<int, 8> vehicleDrawOrder(int current);

// RECOMP (network game, round mp-net-parity3): one vehicle's animation as a window drew it
// last, for the clients (ShowState::vehicleAnims).
struct VehicleAnimState {
    static constexpr int kMaxKey = 2 * 8 + 4; // key(mode 2, facing 4)
    int32_t key = -1;
    uint32_t start = 0;
    int32_t base = 0, countdown = 0;
    bool operator==(const VehicleAnimState& o) const {
        return key == o.key && start == o.start && base == o.base && countdown == o.countdown;
    }
    bool operator!=(const VehicleAnimState& o) const { return !(*this == o); }
    bool valid() const { return key >= -1 && key <= kMaxKey && base >= 0 && base < 4 && countdown >= -8 && countdown <= 8; }
};

class VehicleAnimation {
public:
    // mode 0 plane, 1 driving, 2 standing (DS:1994 column); facing 1-4.
    static int key(int mode, int facing) { return mode * 8 + facing; }
    // seg2:2B30: a different animation starts at frame 0 with the countdown 0.
    void select(int animation, uint32_t pass) {
        if (animation != key_) { key_ = animation; start_ = pass; base_ = 0; countdown_ = 0; }
    }
    // The Master-Rallye start (seg2:5E4D-5E7D): seg2:5067 writes the animation +0x20
    // directly (seg2:515B / 519C, no seg2:2B30: the frame +0x2C runs on), then +0x1E =
    // animation word 0 - slot (4 - slot), a frame phase per vehicle.
    void rephase(int animation, uint32_t pass, int countdown) {
        base_ = key_ < 0 ? 0 : frame(pass);
        key_ = animation;
        start_ = pass;
        countdown_ = countdown;
    }
    int frame(uint32_t pass) const { return (base_ + vehicleFrame(pass - start_, 4, 4, countdown_)) % 4; }
    int key() const { return key_; } // -1 before the first select
    VehicleAnimState state() const { return {key_, start_, base_, countdown_}; }
    // RECOMP (a network client): the host window's animation of the same key, so the frames
    // run in the host's phase although this window selected it at another pass.
    void adopt(const VehicleAnimState& s) {
        key_ = s.key, start_ = s.start, base_ = s.base, countdown_ = s.countdown;
    }

private:
    int key_ = -1;
    uint32_t start_ = 0;
    int base_ = 0;      // frame +0x2C when the countdown was set
    int countdown_ = 0; // countdown +0x1E then
};

} // namespace dtvr
