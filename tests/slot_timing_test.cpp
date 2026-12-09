// SPDX-License-Identifier: GPL-3.0-only
// Tests of the slot window's timing (src/slot_timing.hpp): a human's keys, a computer's
// spin by itself, and (recomp, network game) a follower that plays the same spin from the
// player's events: the same lever, stop pass and frames, late messages caught up, a
// cancelled roll closed at once, a finished spin ended without its slide-out.
#include "slot_timing.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t T = SlotTiming::kTickMs;

std::string frames(const SlotTiming& t, int pass) {
    SlotRecords r(t.reels());
    t.play(r, pass);
    std::string out;
    for (const SlotFrame& f : r.frames()) out += f.name + "@" + std::to_string(f.x) + "," + std::to_string(f.y) + ";";
    return out;
}

// The first pass after the lever in which a stop key is taken.
int firstStopPass(const std::vector<int>& reels) {
    SlotTiming t;
    t.start(reels, 0, SlotTiming::Mode::Keys);
    const uint32_t lever = SlotTiming::kSlideTime;
    t.key(lever);
    for (int p = 1; p < 2000; ++p)
        if (t.key(lever + uint32_t(p) * T) == 3) return p;
    return -1;
}

} // namespace

int main() {
    const std::vector<int> reels{3, 5, 1};
    const uint32_t in = SlotTiming::kSlideTime;

    // A human's keys: lever, stop, slide-out; show() reports each event's pass.
    {
        SlotTiming t;
        t.start(reels, 0, SlotTiming::Mode::Keys);
        CHECK(t.key(in - 1) == 0);                 // still sliding in
        CHECK(!t.show(4).lever && t.show(4).spin == 4);
        CHECK(t.key(in) == 1);                     // the lever
        CHECK(t.show(4).lever && t.show(4).pass == 0 && t.show(4).stopPass == -1);
        const int stop = firstStopPass(reels);
        CHECK(stop > 0);
        CHECK(t.key(in + uint32_t(stop) * T) == 3);
        CHECK(t.show(4).stopPass == stop && t.show(4).pass == stop);
        CHECK(t.key(in + uint32_t(stop + 1) * T) == 0); // state 3: a further key does nothing
        uint32_t now = in + uint32_t(stop) * T;
        while (!t.stopped(now)) now += T;
        CHECK(!t.released(now));
        CHECK(t.active(now) && t.key(now) == 2);
        CHECK(t.released(now)); // seg2:6B08: its sound 2, then the slide-out
        CHECK(t.show(4).released);
        CHECK(t.active(now + SlotTiming::kSlideTime - 1) && !t.active(now + SlotTiming::kSlideTime));
    }
    // A computer's spin runs by itself: the lever at the slide-in, out after its hold.
    {
        SlotTiming t;
        t.start(reels, 0, SlotTiming::Mode::Automatic);
        CHECK(t.leverPulled(in) && !t.leverPulled(in - 1));
        uint32_t now = in;
        while (!t.stopped(now)) now += T;
        CHECK(!t.released(now + SlotTiming::kComputerHold - 1) && t.released(now + SlotTiming::kComputerHold));
        CHECK(t.active(now + SlotTiming::kComputerHold + SlotTiming::kSlideTime - 1));
        CHECK(!t.active(now + SlotTiming::kComputerHold + SlotTiming::kSlideTime + T));
    }
    // Protocol 12: every window runs on the host's presentation clock, so a follower takes
    // the roller's lever and slide-out times as they are: the same frames at the same time,
    // however late the messages come.
    {
        SlotTiming roller, follower;
        roller.start(reels, 0, SlotTiming::Mode::Keys);
        follower.start(reels, 0, SlotTiming::Mode::Follow);
        CHECK(roller.key(in + 3) == 1);
        CHECK(follower.follow(roller.show(1), in + 3 + 2 * T) == 1); // two passes late
        CHECK(follower.passAt(in + 3) == 0 && follower.leverPulled(in + 3) && !follower.leverPulled(in + 2));
        const int stop = firstStopPass(reels);
        CHECK(roller.key(in + 3 + uint32_t(stop) * T + 7) == 3);
        CHECK(follower.follow(roller.show(1), in + 3 + uint32_t(stop + 3) * T) == 2);
        for (int p = 0; p < stop + 200; p += 7) CHECK(frames(follower, p) == frames(roller, p));
        uint32_t now = in + 3 + uint32_t(stop) * T;
        while (!roller.stopped(now)) now += T;
        CHECK(roller.key(now + 11) == 2);
        follower.follow(roller.show(1), now + 11 + 5 * T);
        CHECK(follower.active(now + 11 + SlotTiming::kSlideTime - 1) && !follower.active(now + 11 + SlotTiming::kSlideTime));
        CHECK(roller.active(now + 11 + SlotTiming::kSlideTime - 1) && !roller.active(now + 11 + SlotTiming::kSlideTime));
    }
    // Without the times (a report of protocol 10, `legacy`): a follower plays the player's spin
    // from his events: no keys of its own, the same lever, stop pass and frames, the slide-out
    // when he lets it go.
    const auto legacy = [](SlotShow s) {
        s.leverAt = s.releasedAt = SlotTiming::kNever;
        return s;
    };
    {
        SlotTiming roller, follower;
        roller.start(reels, 0, SlotTiming::Mode::Keys);
        follower.start(reels, 50, SlotTiming::Mode::Follow);
        CHECK(follower.key(1000) == 0 && !follower.leverPulled(1000)); // waits for his lever
        CHECK(roller.key(in) == 1);
        const uint32_t lag = 100; // each message arrives 100 ms later
        CHECK(follower.follow(legacy(roller.show(1)), in + lag) == 1);
        CHECK(follower.follow(legacy(roller.show(1)), in + lag + 5 * T) == 0); // taken once
        const int stop = firstStopPass(reels);
        CHECK(roller.key(in + uint32_t(stop) * T) == 3);
        const uint32_t seen = in + lag + uint32_t(stop) * T;
        CHECK(follower.follow(legacy(roller.show(1)), seen) == 2);
        CHECK(follower.stopKeyPass() == stop && follower.passAt(seen) == stop);
        for (int p = 0; p < stop + 200; p += 7) CHECK(frames(follower, p) == frames(roller, p));
        uint32_t now = in + uint32_t(stop) * T;
        while (!roller.stopped(now)) now += T;
        CHECK(roller.key(now) == 2);
        CHECK(follower.active(now + lag));
        follower.follow(legacy(roller.show(1)), now + lag);
        CHECK(follower.active(now + lag + SlotTiming::kSlideTime - 1) && !follower.active(now + lag + SlotTiming::kSlideTime));
    }
    // A lever message later than the stop's catches up (the pass reported is reached at
    // once); a report never sets the follower back.
    {
        SlotTiming roller, follower;
        roller.start(reels, 0, SlotTiming::Mode::Keys);
        follower.start(reels, 0, SlotTiming::Mode::Follow);
        roller.key(in);
        follower.follow(legacy(roller.show(1)), in + 300); // 300 ms late
        const int stop = firstStopPass(reels);
        roller.key(in + uint32_t(stop) * T);
        const uint32_t seen = in + 100 + uint32_t(stop) * T; // 100 ms late
        follower.follow(legacy(roller.show(1)), seen);
        CHECK(follower.passAt(seen) == stop);
        SlotShow old = legacy(roller.show(1));
        old.pass = 0;
        follower.follow(old, seen + 40 * T);
        CHECK(follower.passAt(seen + 40 * T) == stop + 40);
    }
    // A roll taken back closes the follower at once; the cancel's pass is reported.
    {
        SlotTiming roller, follower;
        roller.start(reels, 0, SlotTiming::Mode::Keys);
        follower.start(reels, 0, SlotTiming::Mode::Follow);
        roller.key(in);
        follower.follow(roller.show(2), in);
        CHECK(roller.cancellable(in + 3 * T));
        roller.cancel(in + 3 * T);
        CHECK(!roller.active(in + 3 * T) && roller.show(2).cancelled && roller.show(2).pass == 3);
        follower.follow(roller.show(2), in + 4 * T);
        CHECK(!follower.active(in + 4 * T));
    }
    // The spin is over in the game without the slide-out: before the lever the follower
    // closes, after it the window slides out after its count.
    {
        SlotTiming a, b;
        a.start(reels, 0, SlotTiming::Mode::Follow);
        a.endFollow(in + 10);
        CHECK(!a.active(in + 10));
        b.start(reels, 0, SlotTiming::Mode::Follow);
        SlotShow lever;
        lever.spin = 1;
        lever.lever = true;
        b.follow(lever, in);
        b.endFollow(in + T);
        uint32_t now = in;
        while (!b.stopped(now)) now += T;
        CHECK(b.active(now) && !b.active(now + SlotTiming::kSlideTime));
        // Keys and Automatic windows are not followers.
        SlotTiming k;
        k.start(reels, 0, SlotTiming::Mode::Keys);
        CHECK(k.follow(lever, in) == 0 && !k.leverPulled(in));
        k.endFollow(in);
        CHECK(k.active(in));
        // The host drives on for a lost player: the follower takes this window's keys.
        SlotTiming f;
        f.start(reels, 0, SlotTiming::Mode::Follow);
        f.takeOver();
        CHECK(f.mode() == SlotTiming::Mode::Keys && f.key(in) == 1);
    }

    { // A followed spin ends with the game's (endFollow); the Risiko card's is never pending.
        CHECK(followedSpinOver(true, false, false));   // a roll: its move has started
        CHECK(!followedSpinOver(true, true, false));   // still pending: the window runs
        CHECK(!followedSpinOver(false, false, false)); // a later spin: not this window's
        CHECK(!followedSpinOver(true, false, true));   // Risiko (seg7:6776): the window runs on
        // The Risiko window (seg7:680B) only after the card's slot window has closed.
        CHECK(risikoWindowShown(true, true, false));
        CHECK(!risikoWindowShown(true, true, true));   // the slot window still on the map
        CHECK(!risikoWindowShown(true, false, false)); // its slot window has not opened yet
        CHECK(!risikoWindowShown(false, true, false));
        // A follower of a Risiko spin waits for the player's lever instead of closing.
        SlotTiming r;
        r.start(reels, 0, SlotTiming::Mode::Follow);
        if (followedSpinOver(true, false, true)) r.endFollow(in);
        CHECK(r.active(in + 100 * T) && !r.leverPulled(in + 100 * T));
        SlotShow lever;
        lever.spin = 1;
        lever.lever = true;
        lever.leverAt = in;
        CHECK(r.follow(lever, in) == 1 && r.leverPulled(in));
    }

    {
        // The stamp's pass (passOrNone): -1 while the lever waits, also long after the
        // slide-in (the plain difference to kNever would wrap), then the passes since it.
        SlotTiming t;
        t.start({1, 2, 3}, 0, SlotTiming::Mode::Keys);
        const uint32_t in = SlotTiming::kSlideTime;
        CHECK(t.passOrNone(0) == -1 && t.passOrNone(in) == -1 && t.passOrNone(in + 3920 * T) == -1);
        const uint32_t lever = in + 50 * T;
        CHECK(t.key(lever) == 1);
        CHECK(t.passOrNone(lever - 1) == -1);
        CHECK(t.passOrNone(lever) == 0 && t.passOrNone(lever + 7 * T) == 7);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
