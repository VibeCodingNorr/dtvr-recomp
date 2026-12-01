// SPDX-License-Identifier: GPL-3.0-only
// The waits of rally.exe's computer player while it drives the original windows (no SDL;
// round computer-waits, plan in docs/formats.md "Computers in the windows").
//
// seg6:0F60(n) runs the game pass seg2:1C37 plus the pump seg6:03F7 `n >> 5` times
// (seg6:0F80-0FA8), each pass paced to 20 ms by seg6:0CDF(20). seg6:0EDE(n) first
// multiplies n by the pause factor (seg6:0EF2 -> seg6:0E3A: DS:858E[DS:1642], the keys
// 1-4 setting) and truncates (_ftol, seg6:0F18), then waits the same way. Both return at
// once while DS:16 is set, the end of a demo (seg6:0F20 / 0F74).
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace dtvr {

constexpr int kGamePassMs = 20; // seg6:0CDF(20) in seg2:1C37

struct ReplayWait {
    enum class Kind { Passes, Paused } kind = Kind::Passes; // seg6:0F60 / seg6:0EDE
    int n = 0;                                              // the argument in "ms"
};
inline ReplayWait passWait(int n) { return {ReplayWait::Kind::Passes, n}; }   // seg6:0F60(n)
inline ReplayWait pausedWait(int n) { return {ReplayWait::Kind::Paused, n}; } // seg6:0EDE(n)

struct ReplayTiming {
    double pauseFactor = 1.0; // Settings::pauseFactor(), DS:858E[DS:1642]
    bool demoEnding = false;  // DS:16
    // Recomp hook for "Computerzüge" (Settings::computerTempo): a divisor of the waits.
    // Pending user decision; the game window passes 1 (rally.exe's timing).
    int tempo = 1;
};

// The game passes of one wait.
int replayPasses(const ReplayWait& wait, const ReplayTiming& timing);
// The same in milliseconds (passes x 20 ms, divided by the tempo hook).
uint32_t replayMs(const ReplayWait& wait, const ReplayTiming& timing);

// seg5:6D20 states 1-3 at a computer's turn start: one pass for state 1 (the card choice,
// seg5:7386), one for state 2 / 3, whose seg6:1532 waits seg6:0F60(1000) (seg6:1546)
// before it posts WM_COMMAND 0x406 / 0x407 to the main window (seg6:155F); that command
// closes ONFIELD (seg4:0B76). The time ONFIELD stays open for a computer.
uint32_t computerFirstCommandMs(const ReplayTiming& timing);

// A sequence of steps, each after its wait: the presentation asks `take` every frame and
// performs the returned step (an index into its own list of actions).
class ReplayCursor {
public:
    struct Step { ReplayWait wait; int action = 0; };
    void start(std::vector<Step> steps, const ReplayTiming& timing, uint32_t now);
    void clear() { steps_.clear(); next_ = 0; }
    bool active() const { return next_ < steps_.size(); }
    // The action of the next step once its wait has passed, else -1. Every step waits
    // from the moment the step before it was taken.
    int take(uint32_t now);

private:
    std::vector<Step> steps_;
    ReplayTiming timing_;
    size_t next_ = 0;
    uint32_t since_ = 0;
};

} // namespace dtvr
