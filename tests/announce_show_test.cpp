// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement's loop (seg7:3BB5..46E8, 4730..4B85) pass by pass with
// scripted voices.
#include "announce_show.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dtvr;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

// Voices last a fixed number of passes; talking is reported for passes [talkFrom, talkTo)
// of a voice, the cue from pass `cueAt` on (-1: none).
struct FakeIo : AnnounceShow::Io {
    int pass = 0, voiceStart = 0, voiceLength = 0;
    int length = 50, hebelLength = 40, talkFrom = 5, talkTo = 10, cueAt = -1;
    bool stopped = false;
    int armed = 0, lightPasses = 0, settled = 0;
    struct Event { int pass; std::string what; };
    std::vector<Event> events;

    void begin(int n, const std::string& what) {
        voiceStart = pass;
        voiceLength = n;
        stopped = false;
        events.push_back({pass, what});
    }
    int pos() const { return pass - voiceStart; }
    bool voicePlaying() override { return !stopped && pos() < voiceLength; }
    bool talking() override { return voicePlaying() && pos() >= talkFrom && pos() < talkTo; }
    bool cue() override { return !stopped && cueAt >= 0 && pos() > cueAt; }
    void playVoice(AnnounceShow::Voice v) override {
        static const char* names[] = {"part01", "part02", "part03", "town", "part04", "master1", "master2"};
        begin(length, names[int(v)]);
    }
    void playHebel() override { begin(hebelLength, "hebel"); }
    void stopVoice() override { stopped = true; events.push_back({pass, "stop"}); }
    void armLight() override { ++armed; }
    void lightPass() override { ++lightPasses; }
    void settleLight() override { ++settled; }
    int at(const std::string& what) const {
        for (const auto& e : events)
            if (e.what == what) return e.pass;
        return -1;
    }
};

bool named(const AnnounceShow& s, const char* name) { return std::strcmp(s.master().name(), name) == 0; }

// Runs passes until the show ends or `limit`; the voice of `start` begins in pass 0.
int run(AnnounceShow& s, FakeIo& io, int limit, int keyAt = -1) {
    for (; io.pass < limit && !s.finished(); ++io.pass) {
        s.pass(io);
        if (io.pass == keyAt) s.key(io);
    }
    return io.pass;
}

void testModeOne() {
    AnnounceShow s;
    FakeIo io;
    s.start(1);
    io.begin(io.length, "part01");
    check(s.state() == 1 && s.leverShown(), "start: state 1, lever shown");
    // Pass 6: talking holds DS:4800 on frame 0 (rd014) before the step (countdown 2 -> 1).
    for (; io.pass <= 6; ++io.pass) s.pass(io);
    check(named(s, "rd014") && s.master().countdown == 1, "talk interval holds rd014");
    run(s, io, 51);
    check(s.state() == 2 && !s.leverShown() && s.master().def == &kBilanzPull, "Part01 ended: the pull, lever cleared");
    check(io.armed == 0, "light not armed yet");
    run(s, io, 50 + 37);
    // The pull starts in pass 50; frame 9 with countdown 1 is seen at its pass 35 (frame i
    // from pass 4i - 3, held 4 passes; countdown 1 in its third).
    check(io.at("hebel") == 50 + 35 && io.armed == 1, "Hebel01 and the light at pull frame 9, countdown 1");
    check(io.lightPasses == 2, "the arming pass counts as a light pass");
    run(s, io, 300);
    // Hebel01 ends at pass 125 (40 passes); the pull is past frame 13 by then.
    check(io.at("part02") == 125 && s.master().def != &kBilanzPull, "Part02 when Hebel01 ended past frame 13");
    check(io.at("part03") == 175 && io.settled == 1, "Part03 and the light settled when Part02 ended");
    check(io.at("town") == 225 && io.at("part04") == 275, "town and Part04 follow their voices");
    check(s.state() == 6 && s.leverShown() && s.master().def == &kBilanzSpeaking, "Part04: DS:4800 and the lever again");
    check(!s.finished(), "Part04 still playing");
    run(s, io, 400);
    check(s.finished() && io.pass == 326, "ends with the voice over and 30 passes in state 6");
}

void testHoldOnFourDuringPart02() {
    AnnounceShow s;
    FakeIo io;
    s.start(2);
    io.begin(io.length, "part01");
    run(s, io, 125 + 7);
    check(s.state() == 3 && named(s, "HEBEL04"), "talk interval of Part02 holds HEBEL04");
    check(s.master().repeats == 999, "DS:4938 with 999 repetitions");
}

void testCueRaisesTheShowMaster() {
    AnnounceShow s;
    FakeIo io;
    s.start(1);
    io.begin(io.length, "part01");
    run(s, io, 276);
    io.cueAt = 20;
    io.voiceLength = 200;
    run(s, io, 275 + 22);
    check(s.master().def == &kAnnounceRise && s.master().x == 0x50 && s.master().y == 0x8F, "the cue: sm_rlyy at (0x50, 0x8F)");
    check(named(s, "sm_rlyy2"), "the rise record steps to its second frame in its first pass");
    run(s, io, 275 + 21 + 20);
    check(s.master().def == &kAnnounceRisen && s.master().repeats == 999, "DS:4B48 held with 999 repetitions");
    check(named(s, "sm_rlyy5"), "the risen show master");
}

void testKeyBeforeState4() {
    AnnounceShow s;
    FakeIo io;
    s.start(1);
    io.begin(io.length, "part01");
    run(s, io, 140, 130); // in state 3 (Part02 from pass 125)
    check(io.at("stop") == 130 && io.settled >= 1, "key: voice stopped, light settled");
    check(io.at("town") == 131 && io.at("part03") == -1, "Part03 skipped: the town in the next pass");
    check(s.leverShown() && s.master().def == &kBilanzHold && s.master().repeats == 9999, "key: DS:4938 and the lever");
}

void testKeyEndsLateStates() {
    AnnounceShow s;
    FakeIo io;
    s.start(1);
    io.begin(io.length, "part01");
    run(s, io, 280, 278); // state 6
    check(s.finished() && io.pass == 279, "key in state 6 ends the loop");
}

void testModeThree() {
    AnnounceShow s;
    FakeIo io;
    s.start(3);
    io.begin(io.length, "master1");
    check(s.state() == 0, "mode 3 starts in state 0");
    run(s, io, 51);
    check(io.at("master2") == 50 && io.settled == 1 && s.leverShown(), "Master2 with the light, no pull");
    io.pass = 56;
    io.voiceStart = 50;
    s.pass(io);
    check(named(s, "rd014") && s.master().frame == 4, "Master2 talking holds frame 4");
    ++io.pass;
    run(s, io, 200);
    check(s.finished() && io.pass == 131, "ends 30 passes after Master2 ended (state 2)");

    AnnounceShow k;
    FakeIo kio;
    k.start(3);
    kio.begin(kio.length, "master1");
    run(k, kio, 20, 10);
    check(kio.at("stop") == 10 && kio.at("master2") == 11 && k.state() == 1, "key during Master1: Master2 next pass");
    run(k, kio, 40, 30);
    check(k.finished() && kio.pass == 31, "key during Master2 ends the loop");
}

} // namespace

int main() {
    testModeOne();
    testHoldOnFourDuringPart02();
    testCueRaisesTheShowMaster();
    testKeyBeforeState4();
    testKeyEndsLateStates();
    testModeThree();
    if (failures) return 1;
    std::puts("announce show: ok");
    return 0;
}
