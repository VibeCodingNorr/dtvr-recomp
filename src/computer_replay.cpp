// SPDX-License-Identifier: GPL-3.0-only
#include "computer_replay.hpp"

namespace dtvr {

int replayPasses(const ReplayWait& wait, const ReplayTiming& timing) {
    if (timing.demoEnding || wait.n <= 0) return 0; // seg6:0F20 / 0F74: DS:16 returns at once
    unsigned n = unsigned(wait.n);
    if (wait.kind == ReplayWait::Kind::Paused)
        n = unsigned(double(n) * timing.pauseFactor); // seg6:0F15 fmulp, seg6:0F18 _ftol (truncates)
    return int((n & 0xFFFF) >> 5);                    // seg6:0F2F / 0F83: shr ax, 5 (16-bit)
}

uint32_t replayMs(const ReplayWait& wait, const ReplayTiming& timing) {
    const uint32_t ms = uint32_t(replayPasses(wait, timing)) * kGamePassMs;
    return ms / uint32_t(timing.tempo > 0 ? timing.tempo : 1);
}

uint32_t computerFirstCommandMs(const ReplayTiming& timing) {
    // Two state-machine passes (states 1 and 2 / 3) and seg6:1532's seg6:0F60(1000).
    return 2 * kGamePassMs / uint32_t(timing.tempo > 0 ? timing.tempo : 1) + replayMs(passWait(1000), timing);
}

std::vector<ReplayCursor::Step> cardPressSteps() {
    // One game pass (32 >> 5) to state 9 / the discard loop's seg2:1C37, then seg3:4161.
    return {{passWait(32), kCardPressFocus}, {passWait(1500), kCardPressSpace}};
}

std::vector<ReplayCursor::Step> targetChoiceSteps() {
    return {{pausedWait(1500), kTargetChoiceClose}};
}

void ReplayCursor::start(std::vector<Step> steps, const ReplayTiming& timing, uint32_t now) {
    steps_ = std::move(steps);
    timing_ = timing;
    next_ = 0;
    since_ = now;
}

int ReplayCursor::take(uint32_t now) {
    if (!active()) return -1;
    const Step& s = steps_[next_];
    if (now - since_ < replayMs(s.wait, timing_)) return -1;
    since_ = now;
    ++next_;
    return s.action;
}

} // namespace dtvr
