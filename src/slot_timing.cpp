// SPDX-License-Identifier: GPL-3.0-only
#include "slot_timing.hpp"

#include <algorithm>

namespace dtvr {

void SlotTiming::start(const std::vector<int>& reels, uint32_t now, Mode mode) {
    reels_ = reels;
    if (reels_.size() > 5) reels_.resize(5);
    slidIn_ = now + kSlideTime; // seg2:6597: the window slides in first
    mode_ = mode;
    // State 1: a computer's loop posts the key at once (seg2:65B2), a human pulls the
    // lever with Enter or Space (seg2:6A09); a follower waits for the player's lever.
    lever_ = mode == Mode::Automatic ? slidIn_ : kNever;
    stopKeyPass_ = -1;
    released_ = kNever;
    eventPass_ = 0;
    cancelled_ = false;
    recompute();
}

void SlotTiming::play(SlotRecords& records, int last) const {
    records.pullLever();
    for (int p = 0; p <= last; ++p) {
        if (p == stopKeyPass_) records.stopReels(); // the key is handled before the pass's advance
        records.pass();
    }
}

void SlotTiming::recompute() {
    startPass_ = stopPass_ = -1;
    if (lever_ == kNever || reels_.empty()) return;
    SlotRecords records(reels_);
    records.pullLever();
    for (int p = 0; p < 5000 && stopPass_ < 0; ++p) {
        if (p == stopKeyPass_) records.stopReels();
        records.pass();
        if (startPass_ < 0 && records.reelsStarted()) startPass_ = p;
        if (records.state() == 4) stopPass_ = p;
    }
}

uint32_t SlotTiming::reelStart() const {
    // seg2:7671 runs when the lever's DS:2292 ends; DS:2338 swings it back meanwhile.
    return startPass_ < 0 ? kNever : lever_ + uint32_t(startPass_) * kTickMs;
}

uint32_t SlotTiming::stopTime() const {
    return stopPass_ < 0 ? kNever : lever_ + uint32_t(stopPass_) * kTickMs;
}

uint32_t SlotTiming::releaseTime() const {
    // seg2:664E: a computer's loop posts the key after 30 passes in state 4; a human
    // presses Enter or Space (seg2:6B08 -> 67B8).
    if (stopTime() == kNever) return kNever;
    return mode_ == Mode::Automatic ? std::min(stopTime() + kComputerHold, released_) : released_;
}

bool SlotTiming::stopped(uint32_t now) const {
    if (reels_.empty()) return true;
    return now >= stopTime();
}

bool SlotTiming::active(uint32_t now) const {
    if (reels_.empty()) return false;
    const uint32_t out = releaseTime();
    return out == kNever || now < out + kSlideTime;
}

bool SlotTiming::cancellable(uint32_t now) const {
    if (reels_.empty() || now < slidIn_) return false;
    return lever_ == kNever || (stopKeyPass_ < 0 && !stopped(now)); // states 1 and 2
}

int SlotTiming::key(uint32_t now) {
    // The procedure does not ask who plays: a key also shortens a computer's spin.
    // A follower's spin is played at another machine (recomp).
    if (reels_.empty() || now < slidIn_ || mode_ == Mode::Follow) return 0;
    if (lever_ == kNever) { // state 1: the lever (seg2:6A09)
        lever_ = now;
        eventPass_ = 0;
        recompute();
        return 1;
    }
    if (!stopped(now)) {
        // seg2:6AA2: state 2 ends the reels' turns (state 3), except while the lever
        // definition DS:2292 still plays; a further key in state 3 does nothing.
        const int pass = passAt(now);
        if (stopKeyPass_ >= 0 || pass <= startPass_) return 0;
        stopKeyPass_ = eventPass_ = pass;
        recompute();
        return 3;
    }
    if (released_ == kNever) { // state 4: slide out
        released_ = now;
        eventPass_ = passAt(now);
        return 2;
    }
    return 0;
}

int SlotTiming::slideOffset(uint32_t now) const {
    const uint32_t in = slidIn_ - kSlideTime;
    if (now < slidIn_) // seg2:6777: each step first moves, then waits
        return kSlideStep * std::min(kSlideSteps, int((now - in) / kSlideMs) + 1);
    const uint32_t out = releaseTime();
    if (out == kNever || now < out) return kSlideStep * kSlideSteps;
    return kSlideStep * std::max(0, kSlideSteps - (int((now - out) / kSlideMs) + 1)); // seg2:6817
}

SlotShow SlotTiming::show(int32_t spin) const {
    SlotShow s;
    s.spin = spin;
    s.lever = lever_ != kNever;
    s.pass = s.lever ? eventPass_ : 0;
    s.stopPass = stopKeyPass_;
    s.released = released_ != kNever;
    s.cancelled = cancelled_;
    s.leverAt = lever_;
    s.releasedAt = released_;
    return s;
}

void SlotTiming::cancel(uint32_t now) {
    if (lever_ != kNever && now >= lever_) eventPass_ = passAt(now);
    cancelled_ = true;
    close();
}

int SlotTiming::follow(const SlotShow& show, uint32_t now) {
    if (mode_ != Mode::Follow || reels_.empty()) return 0;
    if (show.cancelled) {
        cancel(now);
        return 0;
    }
    int taken = 0;
    bool changed = false;
    if (show.lever) {
        // The lever placed so that the reported pass is now (never before the slide-in,
        // never later than a lever placed before: a follower is not set back).
        // Protocol 12: his window's lever time as it is (every window runs on the host's clock).
        const uint32_t back = uint32_t(std::max(0, int(show.pass))) * kTickMs;
        const uint32_t at = std::max(slidIn_, show.leverAt != kNever ? show.leverAt : now >= back ? now - back : 0u);
        if (lever_ == kNever || at < lever_) {
            if (lever_ == kNever) taken |= 1;
            lever_ = at;
            changed = true;
        }
    }
    if (show.stopPass >= 0 && stopKeyPass_ < 0 && lever_ != kNever) {
        stopKeyPass_ = show.stopPass;
        changed = true;
        taken |= 2;
    }
    if (changed) recompute();
    if (show.released && released_ == kNever && lever_ != kNever) {
        const uint32_t stop = stopTime();
        const uint32_t key = show.releasedAt != kNever ? show.releasedAt : now;
        released_ = stop == kNever ? key : std::max(key, stop);
    }
    return taken;
}

void SlotTiming::endFollow(uint32_t now) {
    if (mode_ != Mode::Follow || reels_.empty() || released_ != kNever) return;
    if (lever_ == kNever) {
        close();
        return;
    }
    const uint32_t stop = stopTime();
    released_ = stop == kNever ? now : std::max(now, stop);
}

} // namespace dtvr
