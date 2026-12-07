// SPDX-License-Identifier: GPL-3.0-only
#include "announce_show.hpp"

namespace dtvr {

// The data segment's definitions (delay word, frame count byte +3, frame name pointers
// from +4): DS:4B1E = 3, 5 frames sm_rlyy1..5 (DS:4AF0 ff.); DS:4B48 = 2, 2 frames
// sm_rlyy5 (DS:4B36 / 4B3F). Position (0x50, 0x8F) from seg7:4398 / 4A09.
const SceneRecord kAnnounceRise{0x50, 0x8F, 0, 3, {"sm_rlyy1", "sm_rlyy2", "sm_rlyy3", "sm_rlyy4", "sm_rlyy5"}};
const SceneRecord kAnnounceRisen{0x50, 0x8F, 0, 2, {"sm_rlyy5", "sm_rlyy5"}};

namespace {

// A record as the loop sets it: definition, follow-up, repetitions, frame 0, countdown 0.
ShowRecord record(const SceneRecord& def, const SceneRecord* follow, int repeats, int x, int y) {
    return ShowRecord{&def, follow, 0, repeats, 0, x, y};
}

} // namespace

void AnnounceCalls::record(bool v) {
    if (calls == 0) {
        base = 0;
        baseValue = v;
    } else if (v != (baseValue != (toggles.size() % 2 != 0))) {
        toggles.push_back(calls);
    }
    ++calls;
    if (toggles.size() > kMaxToggles) { // drop the oldest change: the answer there is known
        base = toggles.front();
        baseValue = !baseValue;
        toggles.erase(toggles.begin());
    }
}

bool AnnounceCalls::answer(int32_t call, bool& out) const {
    if (call < base || call >= calls) return false;
    bool v = baseValue;
    for (int32_t t : toggles) {
        if (t > call) break;
        v = !v;
    }
    out = v;
    return true;
}

bool AnnounceCalls::valid() const {
    if (calls < 0 || base < 0 || base > calls || toggles.size() > kMaxToggles) return false;
    if (calls == 0 && (base != 0 || baseValue || !toggles.empty())) return false;
    if (calls > 0 && base == calls) return false; // the last call is always known
    int32_t last = base;
    for (int32_t t : toggles) {
        if (t <= last || t >= calls) return false;
        last = t;
    }
    return true;
}

void AnnounceProgress::recordPass(int before, int after) {
    if (after != before && after >= 0 && after < kStates) entered[size_t(after)] = passes;
    ++passes;
}

void AnnounceProgress::recordKey() {
    ++keys;
    keyPass = passes;
}

bool AnnounceProgress::left(int state, int pass) const {
    const int next = state + 1; // every exit by a voice's end goes to the next state
    return next > 0 && next < kStates && entered[size_t(next)] >= 0 && entered[size_t(next)] <= pass;
}

void AnnounceShow::start(int mode, bool followHost) {
    mode_ = mode;
    following_ = followHost;
    progress_ = host_ = AnnounceProgress{};
    hostKeysTaken_ = 0;
    // seg7:3935..39AD: DS:4800 at (0x4F, 0x9B), follow-up 0, repetitions 999, frame 0, countdown 0.
    master_ = record(kBilanzSpeaking, nullptr, 999, 0x4F, 0x9B);
    lever_ = true;  // seg7:3A36: record 2 = DS:4AE8 at (0x96, 0xB8)
    armed_ = false; // [bp-6]
    finished_ = false;
    counter_ = 0;                   // seg7:37D2
    state_ = mode == 3 ? 0 : 1;     // seg7:4725 / 3BB0
}

void AnnounceShow::hold(int frame) { // seg7:3BFF..3C0D and the like
    master_.countdown = 2;
    master_.frame = frame;
}

bool AnnounceShow::voiceEnded(Io& io) const {
    return following_ ? host_.left(state_, progress_.passes) : !io.voicePlaying();
}

bool AnnounceShow::talking(Io& io) {
    bool v = false;
    if (!following_ || !host_.talk.answer(progress_.talk.calls, v)) v = io.talking();
    progress_.talk.record(v);
    return v;
}

bool AnnounceShow::cue(Io& io) {
    bool v = false;
    if (!following_ || !host_.cue.answer(progress_.cue.calls, v)) v = io.cue();
    progress_.cue.record(v);
    return v;
}

bool AnnounceShow::followPass(Io& io) {
    if (finished_) return false;
    if (host_.keyDue(hostKeysTaken_, progress_.passes)) { // between the passes, as at the host
        hostKeysTaken_ = host_.keys;
        key(io);
        if (finished_) return false;
    }
    if (!host_.made(progress_.passes)) return false;
    pass(io);
    return true;
}

void AnnounceShow::pass(Io& io) {
    if (finished_) return;
    const int before = state_;
    step(io);
    progress_.recordPass(before, state_);
}

void AnnounceShow::step(Io& io) { // the pass itself
    if (counter_ < 0x7530) ++counter_; // seg7:3BB5 / 4730
    if (mode_ == 3) {
        if ((state_ == 0 || state_ == 1) && talking(io)) hold(0); // seg7:476E
        if (state_ == 0 && voiceEnded(io)) {                   // seg7:4795: Master1 ended
            state_ = 1;
            counter_ = 0;
            io.settleLight();               // seg7:47AB..4927: Brussels (DS:A10D), record 4
            io.playVoice(Voice::Master2);   // seg7:493B
        }
        if (state_ == 1) {
            if (talking(io)) hold(4); // seg7:496B
            if (master_.def == &kBilanzSpeaking && cue(io)) // seg7:498A / 49A2
                master_ = record(kAnnounceRise, &kAnnounceRisen, 0, kAnnounceRise.x, kAnnounceRise.y);
            if (master_.def == &kAnnounceRisen) master_.repeats = 999; // seg7:4A31 / 4A4D
            if (voiceEnded(io)) { state_ = 2; counter_ = 0; }      // seg7:4A53
        }
        master_.step(); // seg2:6DCB (seg7:4AAB)
        if (state_ == 2 && counter_ >= 30 && voiceEnded(io)) finished_ = true; // seg7:4B5E
        return;
    }
    if (state_ == 0 || state_ == 1) { // seg7:3BE3
        if (talking(io)) hold(0);    // seg7:3BF3
        if (state_ == 1 && voiceEnded(io)) { // seg7:3C12: Part01 ended -> the pull
            state_ = 2;
            counter_ = 0;
            master_ = record(kBilanzPull, &kBilanzPullFollow, 0, 0x50, 0x9F); // seg7:3C34..3CBB
            lever_ = false;                                                   // seg7:3CB6: record 2 cleared
        }
    }
    // seg7:3CC0: DS:4A30 on frame 9 with countdown 1 arms the light and plays Hebel01.
    if (state_ == 2 && master_.def == &kBilanzPull && master_.frame == 9 && master_.countdown == 1) {
        armed_ = true;
        io.armLight();
        io.playHebel();
    }
    if (armed_) io.lightPass(); // seg7:3D35
    // seg7:3E3D: the voice (Hebel01) ended and the pull past frame 13 or its follow-up.
    if (state_ == 2 && voiceEnded(io) &&
        ((master_.def == &kBilanzPull && master_.frame > 0xD) || master_.def == &kBilanzPullFollow)) {
        master_.def = &kBilanzHold; // seg7:3E92..3EB2: DS:4938, frame 0, countdown 0, repetitions
        master_.frame = 0;          // 999; the follow-up (+4) is left as it was
        master_.countdown = 0;
        master_.repeats = 999;
        io.playVoice(Voice::Part02); // seg7:3ECF
        state_ = 3;
        counter_ = 0;
    }
    if (state_ == 3) {
        if (talking(io)) hold(4);   // seg7:3F09
        if (voiceEnded(io)) {    // seg7:3F28: Part02 ended
            state_ = 4;
            counter_ = 0;
            armed_ = false;          // seg7:3F3E
            io.settleLight();        // seg7:3F43..4000
            io.playVoice(Voice::Part03); // seg7:401D
        }
    }
    if (state_ == 4) {
        if (talking(io)) hold(4);   // seg7:404D
        if (voiceEnded(io)) {    // seg7:406C
            state_ = 5;
            counter_ = 0;
            io.playVoice(Voice::Town); // seg7:4082..4176
        }
    }
    if (state_ == 5 && voiceEnded(io)) { // seg7:417B: no talk test while the town is named
        state_ = 6;
        counter_ = 0;
        master_ = record(kBilanzSpeaking, nullptr, 999, 0x4F, 0x9B); // seg7:419D..4215
        lever_ = true;                                               // seg7:421D..42A4
        io.playVoice(Voice::Part04);                                 // seg7:42C0
    }
    if (state_ == 6) {
        if (talking(io)) hold(0); // seg7:42FA
        if (master_.def == &kBilanzSpeaking && cue(io)) // seg7:4319 / 4331
            master_ = record(kAnnounceRise, &kAnnounceRisen, 0, kAnnounceRise.x, kAnnounceRise.y);
        if (master_.def == &kAnnounceRisen) master_.repeats = 999; // seg7:43C0 / 43DC
    }
    master_.step(); // seg2:6DCB (seg7:4424)
    if (state_ == 6 && counter_ >= 30 && voiceEnded(io)) finished_ = true; // seg7:46C1..46DD
}

void AnnounceShow::key(Io& io) {
    if (finished_) return;
    progress_.recordKey();
    if (mode_ == 3) { // seg7:4B38
        if (state_ != 0) { finished_ = true; return; }
        counter_ = 999; // seg7:4B49..4B59: DS:A29C = 1, state 0, the voice stops
        io.stopVoice();
        return;
    }
    // seg7:44BA: states up to 4 (the test at 44CA reads a far pointer, never 0); else the
    // loop ends (seg7:46E3).
    if (state_ > 4) { finished_ = true; return; }
    master_ = record(kBilanzHold, nullptr, 9999, 0x50, 0x9F); // seg7:44D8..4550
    lever_ = true;                                            // seg7:4558..45DF, repetitions 9999
    io.settleLight();                                         // seg7:45E4..46A1
    state_ = 4;                                               // seg7:46A7..46B7
    counter_ = 999;
    armed_ = false;
    io.stopVoice();                                           // seg7:46BC
}

} // namespace dtvr
