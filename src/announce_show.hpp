// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement's loop pass by pass (no SDL): rally.exe's seg7:3BB5..46E8
// (modes 1 / 2) and seg7:4730..4B85 (mode 3) with the show master's record 0 (DS:30),
// the lever record 2, the voices and the light's arming, stepped as seg2:6DCB.
// Evidence in docs/formats.md "Destination announcement".
#pragma once

#include "balance_players.hpp" // ShowRecord and the shared definitions DS:4800 / 4A30 / 4968 / 4938
#include "scene_record.hpp"

namespace dtvr {

extern const SceneRecord kAnnounceRise; // DS:4B1E intro\sm_rlyy1-5, delay 3, at (0x50, 0x8F)
extern const SceneRecord kAnnounceRisen; // DS:4B48 sm_rlyy5 twice, delay 2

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
    void start(int mode);
    // One pass: the state tests, the step of the records (seg2:6DCB) and the end test
    // (seg7:46C1 / 4B5E: the last state, 30 passes and the voice ended).
    void pass(Io& io);
    // The key test after the pump (seg7:44B1 / 4B38; ZIEL cleared DS:A29C). rally.exe
    // runs it between the step and the end test of a pass; the rebuild applies keys
    // between passes, which differs only where both end the loop.
    void key(Io& io);
    bool finished() const { return finished_; }

    const ShowRecord& master() const { return master_; }
    bool leverShown() const { return lever_; } // record 2 (DS:4AE8), cleared at the pull (seg7:3CB6)
    int state() const { return state_; }       // [bp-0x34]
    int counter() const { return counter_; }   // [bp-0x32]

private:
    void hold(int frame); // a talk interval: countdown 2 and the frame
    ShowRecord master_;
    int mode_ = 1, state_ = 0, counter_ = 0;
    bool lever_ = true, armed_ = false, finished_ = false;
};

} // namespace dtvr
