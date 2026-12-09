// SPDX-License-Identifier: GPL-3.0-only
// The timing of the slot machine window SLOT (seg2:6426 / 6855; no SDL): when it slides
// in, when the lever is pulled, the pass of the stop key, when the reels start and stop
// and when the window slides out again. src/slot_view.hpp draws it.
//
// The states: 1 the lever waits (a human's Enter / Space, seg2:6A09; a computer's loop
// posts the key at once, seg2:65B2), 2 the reels turn until a key (seg2:6AA2) or by
// themselves, 4 the count is shown until a human's key (seg2:6B08) or 30 passes of a
// computer's loop (seg2:664E). Passes are 20 ms (seg2:65C4 -> seg6:0CDF(20)).
//
// RECOMP (network game): a human's spin is shown at the other machines as he plays it.
// His window reports its events (SlotShow: the lever, the stop key's pass, the slide-out);
// the other windows follow them (Mode::Follow) instead of running the spin by themselves,
// so every window shows the same reels turning and stopping at the same pass.
#pragma once

#include "slot_records.hpp"

#include <cstdint>
#include <vector>

namespace dtvr {

// RECOMP: the events of a human's slot window of spin `spin` (Game::spinSerial) as his
// own window played them. `pass` is the pass (since the lever, 0 = the lever's) of the
// last event, so a follower whose message came late catches up instead of lagging.
struct SlotShow {
    int32_t spin = 0;
    bool lever = false;     // the lever is pulled (seg2:6A09)
    int32_t pass = 0;       // the roller's pass at the last event
    int32_t stopPass = -1;  // the pass his stop key was taken in (seg2:6AA2), -1 none
    bool released = false;  // he let the window slide out (seg2:6B08)
    bool cancelled = false; // he took the roll back: the window closed at once (seg2:69AD)
    // Protocol 12: the presentation time (the host window's clock every window runs on) of
    // the lever and of the slide-out key, 0xFFFFFFFF none: a follower takes them as they are.
    uint32_t leverAt = 0xFFFFFFFFu, releasedAt = 0xFFFFFFFFu;
    bool operator==(const SlotShow& o) const {
        return spin == o.spin && lever == o.lever && pass == o.pass && stopPass == o.stopPass && released == o.released
               && cancelled == o.cancelled && leverAt == o.leverAt && releasedAt == o.releasedAt;
    }
    bool operator!=(const SlotShow& o) const { return !(*this == o); }
};

// RECOMP: a follower's spin is over in the game (SlotTiming::endFollow): the game has left
// the spin the window shows (taken back, or its move started after FinishSpin). The Risiko
// card's spin (seg7:6776 -> seg2:6426(1, 5, 0)) is never pending; its window runs while the
// game is in Phase::Risiko, whose light loop starts only after it has closed (seg2:6426
// loops seg2:65C4..667D until DS:A780 = 0; seg7:680B creates the Risiko window after it).
inline bool followedSpinOver(bool sameSpin, bool spinPending, bool risikoPhase) {
    return sameSpin && !spinPending && !risikoPhase;
}

// The Risiko window (seg7:680B) is on the map once the card's slot window has been shown
// and has closed again (seg2:6426 returns only then); nothing of it before or over it.
inline bool risikoWindowShown(bool risikoPhase, bool spinSeen, bool slotActive) {
    return risikoPhase && spinSeen && !slotActive;
}

class SlotTiming {
public:
    // Keys: the window waits for this window's keys (a human here). Automatic: it runs by
    // itself as a computer's (seg2:65B2 / 664E). Follow (recomp): it waits for the events
    // of the human who plays it at another machine (follow()).
    enum class Mode { Keys, Automatic, Follow };

    static constexpr uint32_t kTickMs = 20;
    static constexpr int kSlideSteps = 16, kSlideStep = 16; // seg2:675D: 0x100 >> 4 steps of 0x10
    static constexpr uint32_t kSlideMs = 20;                // seg6:0CDF(0x14): TimerCount milliseconds
    static constexpr uint32_t kSlideTime = kSlideSteps * kSlideMs;
    static constexpr uint32_t kComputerHold = 31 * kTickMs; // seg2:6657: more than 0x1E passes in state 4
    static constexpr uint32_t kNever = 0xFFFFFFFFu;

    // A new spin with the game's reel values (1..6, one to five reels).
    void start(const std::vector<int>& reels, uint32_t now, Mode mode);
    void close() { reels_.clear(); } // DestroyWindow at once, no slide (seg2:69F6)
    const std::vector<int>& reels() const { return reels_; }
    Mode mode() const { return mode_; }

    // Enter / Space (seg2:6B4A): 1 the lever, 3 the stop key, 2 the slide-out, 0 unused.
    // A follower takes no keys (its spin is played elsewhere).
    int key(uint32_t now);
    // seg2:69AD: Escape / Backspace close the window in state 1 or 2.
    bool cancellable(uint32_t now) const;
    bool active(uint32_t now) const;
    bool running(uint32_t now) const { return !reels_.empty() && reelStart() != kNever && now >= reelStart(); }
    bool stopped(uint32_t now) const;
    // The slide-out has begun (seg2:6B08 -> 67B8: a human's key, a computer's posted key
    // after its hold, or a followed player's).
    bool released(uint32_t now) const {
        return !reels_.empty() && releaseTime() != kNever && now >= releaseTime();
    }
    bool leverPulled(uint32_t now) const { return lever_ != kNever && now >= lever_; }
    // The lever's pass is 0. Only meaningful once the lever is pulled (leverPulled(now)):
    // before it lever_ is kNever and the difference wraps; every caller checks it first.
    int passAt(uint32_t now) const { return int((now - lever_) / kTickMs); }
    // RECOMP (debug stamp, --shot-every): the pass since the lever, -1 before the lever.
    int passOrNone(uint32_t now) const { return leverPulled(now) ? passAt(now) : -1; }
    int stopKeyPass() const { return stopKeyPass_; }
    // Pixels the window has moved down from y = -height (seg2:6717 / 67B8).
    int slideOffset(uint32_t now) const;
    // Plays the records from the lever pull up to pass `last`, with the stop key.
    void play(SlotRecords& records, int last) const;

    // RECOMP: this window's events for the other machines (the pass of the last one).
    SlotShow show(int32_t spin) const;
    // seg2:69AD: the window closes at once for a cancelled roll; show() reports it with
    // its pass (the host's view of the reels, Authority::setHostView).
    void cancel(uint32_t now);
    // RECOMP: a follower takes the player's events: the lever (its pass 0 placed so that
    // the reported pass is reached now), his stop key's pass and the slide-out (after its
    // own count at the earliest). An event already taken is not taken again; a later
    // report never sets the follower back. A cancelled roll closes it at once. Returns the
    // events taken now: 1 the lever, 2 the stop key (each plays sound 2 there).
    int follow(const SlotShow& show, uint32_t now);
    // RECOMP: the follower's spin is over in the game (taken back or finished) without
    // its slide-out having come: closed before the lever, else it slides out after its count.
    void endFollow(uint32_t now);
    // RECOMP: the player's spin is played in this window from now on (the host drives on
    // for a lost network player): it takes this window's keys.
    void takeOver() { if (mode_ == Mode::Follow) mode_ = Mode::Keys; }

private:
    void recompute(); // startPass_ / stopPass_ for the current spin
    uint32_t reelStart() const;
    uint32_t stopTime() const;
    uint32_t releaseTime() const;

    std::vector<int> reels_;
    Mode mode_ = Mode::Keys;
    uint32_t slidIn_ = 0;        // the window has slid in
    uint32_t lever_ = kNever;    // the lever was pulled (state 1 -> 2): pass 0
    int stopKeyPass_ = -1;       // the pass of a key in state 2 (seg2:6AA2), -1 none
    int startPass_ = -1, stopPass_ = -1; // seg2:7671 ran / state 4 reached
    uint32_t released_ = kNever; // a human's key after the count
    int32_t eventPass_ = 0;      // the pass of this window's last event (show())
    bool cancelled_ = false;
};

} // namespace dtvr
