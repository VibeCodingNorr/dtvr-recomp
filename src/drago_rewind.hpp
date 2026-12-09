// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity8, no SDL): Dr. Drago's state at the start of each frame while a
// network window waits at a view point for the owner's drive-on (seg2:1DE2 / 1E35; the
// ViewPassMessage of protocol 23). rally.exe runs per pass the drive seg2:1CB0 and then Dr.
// Drago seg2:9F61 (seg2:1C37), so on the owner's screen Dr. Drago sees his holder drive on
// from the owner's pass. A window that learns of that pass later drives the passes it missed
// at once (game_screen_drive.cpp); Dr. Drago had run those passes already with the holder
// standing. The window goes back to his state at the frame start not after the owner's pass
// and runs his passes from there again with the holder's positions of each pass, as hotseat
// would. Only while nothing else of his changed (holder, placement, form change, Hau ab).
#pragma once

#include "drago_vehicle.hpp"

#include <cstdint>
#include <deque>

namespace dtvr {

struct DragoRewindKey {
    int holder = -1, placements = -1, formChanges = 0, handOvers = 0;
    bool operator==(const DragoRewindKey& o) const {
        return holder == o.holder && placements == o.placements && formChanges == o.formChanges
               && handOvers == o.handOvers;
    }
};

class DragoRewind {
public:
    static constexpr size_t kMaxFrames = 400; // more than the 250 passes a drive-on may catch up
    struct Frame {
        uint32_t firstPass = 0; // the frame's first pass (its time / kVehicleTickMs)
        DragoVehicle vehicle;
        DragoTrailFeed feed;
        DragoRewindKey key;
    };
    // The state before the passes of a frame that starts at `firstPass`.
    void record(uint32_t firstPass, const DragoVehicle& vehicle, const DragoTrailFeed& feed,
                const DragoRewindKey& key) {
        if (!frames_.empty() && frames_.back().firstPass >= firstPass) frames_.clear(); // a clock gone back
        frames_.push_back(Frame{firstPass, vehicle, feed, key});
        if (frames_.size() > kMaxFrames) frames_.pop_front();
    }
    void clear() { frames_.clear(); }
    bool empty() const { return frames_.empty(); }
    // The last frame that starts not after `pass`, when its key is `key`; else nullptr.
    const Frame* find(uint32_t pass, const DragoRewindKey& key) const {
        for (auto it = frames_.rbegin(); it != frames_.rend(); ++it)
            if (it->firstPass <= pass) return it->key == key ? &*it : nullptr;
        return nullptr;
    }

private:
    std::deque<Frame> frames_;
};

} // namespace dtvr
