// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement's loop pass by pass (no SDL): rally.exe's seg7:3BB5..46E8
// (modes 1 / 2) and seg7:4730..4B85 (mode 3) with the show master's record 0 (DS:30),
// the lever record 2, the voices and the light's arming, stepped as seg2:6DCB.
// Evidence in docs/formats.md "Destination announcement".
#pragma once

#include "balance_players.hpp" // ShowRecord and the shared definitions DS:4800 / 4A30 / 4968 / 4938
#include "scene_record.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace dtvr {

extern const SceneRecord kAnnounceRise; // DS:4B1E intro\sm_rlyy1-5, delay 3, at (0x50, 0x8F)
extern const SceneRecord kAnnounceRisen; // DS:4B48 sm_rlyy5 twice, delay 2

// RECOMP (network game, round mp-net-announce-follow): how far the host window's
// announcement has come, for the clients (ShowState::announceProgress). rally.exe has one
// screen; its loop leaves a state when the voice device reports the voice ended (seg1:3E64
// at seg7:3C12 / 3E3D / 3F28 / 406C / 417B / 4795 / 4A53). A client's own device ends a
// voice at another pass, so a client's loop takes these exits from the host's record
// instead, at the pass the host took them, and never makes a pass the host has not made.
// RECOMP (network game, round mp-net-announce-poses): the answers one of the loop's device
// questions (seg1:4071 talking, seg1:414C cue) gave, call by call, as the value at call
// `base` and the calls since at which the answer changed (at most kMaxToggles, the oldest
// dropped first; a client further behind asks its own device).
struct AnnounceCalls {
    static constexpr size_t kMaxToggles = 64;
    int32_t calls = 0;          // the questions asked so far
    int32_t base = 0;           // the oldest call still known (== calls when none)
    bool baseValue = false;     // the answer at call `base`
    std::vector<int32_t> toggles; // base < t < calls, increasing: the answer changed at call t
    bool operator==(const AnnounceCalls& o) const {
        return calls == o.calls && base == o.base && baseValue == o.baseValue && toggles == o.toggles;
    }
    void record(bool answer);
    // The answer of call `call` if still known.
    bool answer(int32_t call, bool& out) const;
    bool valid() const; // the decoder's bounds
};

struct AnnounceProgress {
    static constexpr int kStates = 7; // [bp-0x34]: 1..6 (modes 1 / 2), 0..2 (mode 3)
    int32_t passes = 0;               // the passes the host's loop has made
    // The pass in which the host's loop entered state s (-1: not by a pass).
    std::array<int32_t, kStates> entered{{-1, -1, -1, -1, -1, -1, -1}};
    uint32_t keys = 0;   // the keys the host's loop took (seg7:44B1 / 4B38)
    int32_t keyPass = -1; // the passes made before the last of them
    // Round mp-net-announce-poses: the device's answers to the talk test (seg1:4071 at
    // seg7:3BF3 / 3F09 / 404D / 42FA / 476E / 496B) and the cue test (seg1:414C at seg7:4331 /
    // 49A2) the loop asked, in call order (the show master's poses).
    AnnounceCalls talk, cue;
    bool operator==(const AnnounceProgress& o) const {
        return passes == o.passes && entered == o.entered && keys == o.keys && keyPass == o.keyPass && talk == o.talk
               && cue == o.cue;
    }
    bool operator!=(const AnnounceProgress& o) const { return !(*this == o); }
    // Host: one pass made, from state `before` to `after`; a key taken.
    void recordPass(int before, int after);
    void recordKey();
    // Client: the host's loop left `state` by a pass no later than `pass`; the host made `pass`;
    // the host took a key the client has not (`applied` of them taken) before `pass`.
    bool left(int state, int pass) const;
    bool made(int pass) const { return pass < passes; }
    bool keyDue(uint32_t applied, int pass) const { return keys > applied && keyPass <= pass; }
};

class AnnounceShow {
public:
    enum class Voice { Part01, Part02, Part03, Town, Part04, Master1, Master2 };

    // What one pass asks of its surroundings, in the order rally.exe calls it.
    class Io {
    public:
        virtual ~Io() = default;
        virtual bool voicePlaying() = 0; // seg1:3E64
        virtual bool talking() = 0;      // seg1:4071: inside a sync.dat talk interval
        virtual bool cue() = 0;          // seg1:414C: the sync.dat cue has passed
        virtual void playVoice(Voice voice) = 0; // seg1:3579 / 37EA
        virtual void playHebel() = 0;    // %s\FX\HEBEL01.wav through the voice path (seg7:3D04..3D30)
        virtual void stopVoice() = 0;    // seg1:38B7 (waveOutReset)
        virtual void armLight() = 0;     // seg7:3CFA: [bp-6] = 1, [bp-8] = 0
        virtual void lightPass() = 0;    // seg7:3D35..3E37 while [bp-6] != 0
        virtual void settleLight() = 0;  // seg7:3F43 / 45E7 / 4867: DS:A10D = the destination, record 4
    };

    // Modes 1 / 2 (seg7:3935..3BB0): record 0 = DS:4800 at (0x4F, 0x9B), repetitions 999,
    // record 2 = the lever, Part01 plays, state 1. Mode 3 (seg7:46EF..472A): the same
    // records, Master1 plays, state 0. The caller starts the first voice.
    // RECOMP: `followHost` for a network client's window (followHost / followPass).
    void start(int mode, bool followHost = false);
    // One pass: the state tests, the step of the records (seg2:6DCB) and the end test
    // (seg7:46C1 / 4B5E: the last state, 30 passes and the voice ended).
    void pass(Io& io);
    // The key test after the pump (seg7:44B1 / 4B38; ZIEL cleared DS:A29C). rally.exe
    // runs it between the step and the end test of a pass; the rebuild applies keys
    // between passes, which differs only where both end the loop.
    void key(Io& io);
    bool finished() const { return finished_; }
    // RECOMP (network game): the loop as far as it has come (recorded in every window; the
    // host sends it). A following loop takes its states' exits by a voice's end from the
    // host's record (`hostProgress`, AnnounceProgress::left) instead of Io::voicePlaying,
    // the host's keys before the pass they came before, the host's talk / cue answers for its
    // own questions (AnnounceProgress::talk / cue, by call; its own device only for calls the
    // record no longer holds), and makes no pass the host has not: followPass returns false
    // while it waits. The own voices still play.
    const AnnounceProgress& progress() const { return progress_; }
    void hostProgress(const AnnounceProgress& host) { host_ = host; }
    bool followPass(Io& io);

    const ShowRecord& master() const { return master_; }
    bool leverShown() const { return lever_; } // record 2 (DS:4AE8), cleared at the pull (seg7:3CB6)
    int state() const { return state_; }       // [bp-0x34]
    int counter() const { return counter_; }   // [bp-0x32]

private:
    void hold(int frame); // a talk interval: countdown 2 and the frame
    bool voiceEnded(Io& io) const; // !seg1:3E64, or the host's exit (following)
    bool talking(Io& io);          // seg1:4071, or the host's answer (following); recorded
    bool cue(Io& io);              // seg1:414C, likewise
    void step(Io& io); // one pass without the record
    ShowRecord master_;
    int mode_ = 1, state_ = 0, counter_ = 0;
    bool lever_ = true, armed_ = false, finished_ = false;
    bool following_ = false;
    AnnounceProgress progress_, host_;
    uint32_t hostKeysTaken_ = 0;
};

} // namespace dtvr
