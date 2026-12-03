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
    // Recomp: "Computerzüge" (Settings::computerTempo 1 / 2 / 4) divides the waits as it
    // divides the message waits (user decision 2026-12-01); 1 is rally.exe's timing.
    int tempo = 1;
};

// Recomp: whether the game window's replay clock stands still. The recomp Escape menu
// stops every replay wait (rally.exe has no such menu). A message window that opens while
// an executor of the town dialog, the card shop or the forced sale runs (seg1:49D4,
// seg3:4266, seg1:50D1) would run modally inside the SendMessage of the key that caused
// it, so the executor's next wait starts only after it has closed: the clock stands while
// it is open. (None of their keys shows a message in rally.exe: the purchase seg1:7DC5,
// the forced sale seg1:8327, the shop's seg3:47F1 / 4912, the property cards seg3:134D-
// 14AC and the helpers they call contain no seg6:51EA; this keeps the order should one
// appear.)
inline bool replayClockStands(bool recompMenuOpen, bool messageOpen, bool executorRunning) {
    return recompMenuOpen || (messageOpen && executorRunning);
}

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
    // RECOMP (network client): the host's window has taken the next step: take it now.
    int takeNow(uint32_t now) {
        if (!active()) return -1;
        since_ = now;
        return steps_[next_++].action;
    }

private:
    std::vector<Step> steps_;
    ReplayTiming timing_;
    size_t next_ = 0;
    uint32_t since_ = 0;
};

// seg3:4161 on the card window (round computer-card-window): the window opens (0x407 from
// state 3, or seg3:0887(0) for the discard after text 403); one pass later state 9
// (seg5:6F6A) / the discard loop (seg3:10FC -> 1128) calls seg3:4161, which sets the focus
// on the card's SBBUTTON (seg3:41DA, no sound), waits seg6:0F60(1500) (seg3:41E2) and
// posts 0x7EF / VK_SPACE to the focused window (seg3:41EA-41F9).
enum CardPressAction { kCardPressFocus = 0, kCardPressSpace = 1 };
std::vector<ReplayCursor::Step> cardPressSteps();

// SELPLAYER for a computer (seg2:5546 -> 5C02, round computer-select-player): after
// ShowWindow the target's button (DS:8D22 via seg5:7190, the card choice's target) gets
// the focus at once (seg2:5555-5564), then seg6:0EDE(1500) (seg2:556C, with the pause
// factor), DS:94BC = the target (seg2:5574-5579) and DestroyWindow (seg2:5580). No key,
// no sound.
enum TargetChoiceAction { kTargetChoiceClose = 0 };
std::vector<ReplayCursor::Step> targetChoiceSteps();

} // namespace dtvr
