// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement's loop (seg7:3BB5..46E8, 4730..4B85) pass by pass with
// scripted voices.
#include "announce_show.hpp"

#include <algorithm>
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

struct Pose {
    const SceneRecord* def;
    int frame, countdown, repeats;
    bool lever;
    bool operator==(const Pose& o) const {
        return def == o.def && frame == o.frame && countdown == o.countdown && repeats == o.repeats && lever == o.lever;
    }
};
Pose pose(const AnnounceShow& s) {
    return Pose{s.master().def, s.master().frame, s.master().countdown, s.master().repeats, s.leverShown()};
}

// RECOMP (network game): a client's loop follows the host's record. The host runs with its
// voices; the client's own voices last longer (its device ends them later) and the host's
// record reaches it `lag` passes late. The client must take every exit and key at the
// host's pass, make the same light passes, never run ahead and never end by itself.
void testClientFollowsHost(int mode, int keyAt, bool endsByKey, const char* what) {
    AnnounceShow host;
    FakeIo hio;
    hio.cueAt = 20;
    host.start(mode);
    hio.begin(hio.length, mode == 3 ? "master1" : "part01");
    std::vector<AnnounceProgress> record{host.progress()}; // after each host pass
    std::vector<Pose> hostPoses;
    for (; hio.pass < 600 && !host.finished(); ++hio.pass) {
        host.pass(hio);
        hostPoses.push_back(pose(host));
        if (hio.pass == keyAt) host.key(hio);
        record.push_back(host.progress());
    }
    AnnounceShow client;
    FakeIo cio;
    cio.length = 90;
    cio.hebelLength = 70;
    cio.talkFrom = 8; // its own device talks and cues at other passes (round mp-net-announce-poses)
    cio.talkTo = 30;
    cio.cueAt = 45;
    client.start(mode, true);
    cio.begin(cio.length, mode == 3 ? "master1" : "part01");
    const int lag = 3;
    int held = 0;
    bool ahead = false;
    std::vector<Pose> clientPoses;
    for (int tick = 0; tick < 1200 && !client.finished(); ++tick) {
        const AnnounceProgress& seen = record[size_t(std::max(0, std::min(int(record.size()) - 1, tick - lag)))];
        client.hostProgress(seen);
        if (client.followPass(cio)) {
            ++cio.pass;
            clientPoses.push_back(pose(client));
        } else {
            ++held;
        }
        ahead = ahead || client.progress().passes > seen.passes;
        if (tick > int(record.size()) + lag + 5) break; // the host's end closes the window (followHostShow)
    }
    std::string label(what);
    check(!ahead, (label + ": no pass ahead of the host").c_str());
    check(held > 0, (label + ": waits for the host's passes").c_str());
    check(client.progress().passes == record.back().passes, (label + ": made the host's passes").c_str());
    for (const char* v : {"part02", "part03", "town", "part04", "master2", "hebel"})
        check(cio.at(v) == hio.at(v), (label + ": " + v + " at the host's pass").c_str());
    // The host's key comes after its pass keyAt (logged there), the client's before pass keyAt + 1
    // (a key in state 6 only ends the loop).
    check(hio.at("stop") < 0 ? cio.at("stop") == -1 : cio.at("stop") == hio.at("stop") + 1, (label + ": the key between the same passes").c_str());
    check(cio.lightPasses == hio.lightPasses && cio.armed == hio.armed && cio.settled == hio.settled,
          (label + ": the same light passes").c_str());
    check(client.state() == host.state() && client.progress().entered == host.progress().entered, (label + ": the host's states").c_str());
    check(host.finished() && client.finished() == endsByKey, (label + ": ends only by the host's key").c_str());
    // The show master's pose of every pass is the host's: the talk / cue answers by call.
    check(clientPoses.size() == hostPoses.size() && std::equal(clientPoses.begin(), clientPoses.end(), hostPoses.begin()),
          (label + ": the host's show master pose in every pass").c_str());
    check(client.progress().talk == record.back().talk && client.progress().cue == record.back().cue,
          (label + ": the host's talk / cue answers").c_str());
}

// Without the host's answers the client's own device decides the poses (the old drift):
// the test above would see it, so the device answers must differ here.
void testOwnDeviceDiffers() {
    FakeIo a, b;
    b.talkFrom = 8;
    b.talkTo = 30;
    AnnounceShow x, y;
    x.start(1);
    y.start(1);
    a.begin(a.length, "part01");
    b.begin(b.length, "part01");
    bool differs = false;
    for (int i = 0; i < 40; ++i, ++a.pass, ++b.pass) {
        x.pass(a);
        y.pass(b);
        differs = differs || !(pose(x) == pose(y));
    }
    check(differs, "own devices give other poses");
}

// The call record: the answers by call, the oldest changes dropped beyond the bound.
void testCalls() {
    AnnounceCalls c;
    bool v = true;
    check(c.valid() && !c.answer(0, v), "empty record");
    for (int i = 0; i < 10; ++i) c.record(i >= 4 && i < 7);
    check(c.calls == 10 && c.base == 0 && !c.baseValue && c.toggles == std::vector<int32_t>{4, 7} && c.valid(), "toggles");
    bool ok = true;
    for (int i = 0; i < 10; ++i) ok = ok && c.answer(i, v) && v == (i >= 4 && i < 7);
    check(ok && !c.answer(10, v), "answers by call, none beyond");
    AnnounceCalls d;
    for (int i = 0; i < 200; ++i) d.record(i % 2 == 0);
    check(d.toggles.size() == AnnounceCalls::kMaxToggles && d.base == 200 - 1 - int(AnnounceCalls::kMaxToggles) && d.valid(),
          "the oldest changes dropped");
    ok = !d.answer(d.base - 1, v);
    for (int i = d.base; i < 200; ++i) ok = ok && d.answer(i, v) && v == (i % 2 == 0);
    check(ok, "the kept calls answer exactly, older ones not");
    AnnounceCalls bad = c;
    bad.toggles = {7, 4};
    check(!bad.valid(), "toggles out of order refused");
    bad = c;
    bad.base = 10;
    check(!bad.valid(), "the last call unknown refused");
}

// The hotseat / host loop is unchanged by the record: the same events with and without it.
void testRecordOnly() {
    AnnounceShow s;
    FakeIo io;
    s.start(1);
    io.begin(io.length, "part01");
    run(s, io, 400);
    check(s.progress().passes == 326, "the record counts the passes");
    const AnnounceProgress& p = s.progress();
    check(p.entered[1] == -1 && p.entered[2] == 50 && p.entered[3] == 125 && p.entered[4] == 175 && p.entered[5] == 225
              && p.entered[6] == 275,
          "the record holds the passes of the exits");
    check(p.left(1, 50) && !p.left(1, 49) && !p.left(6, 1000), "left: the host's exit at its pass; none after state 6");
    check(p.made(325) && !p.made(326) && p.keys == 0 && !p.keyDue(0, 1000), "made / no key");
}

} // namespace

int main() {
    testModeOne();
    testHoldOnFourDuringPart02();
    testCueRaisesTheShowMaster();
    testKeyBeforeState4();
    testKeyEndsLateStates();
    testModeThree();
    testRecordOnly();
    testCalls();
    testOwnDeviceDiffers();
    testClientFollowsHost(1, -1, false, "mode 1");
    testClientFollowsHost(2, 130, false, "mode 2, key in state 3");
    testClientFollowsHost(1, 278, true, "mode 1, key in state 6");
    testClientFollowsHost(3, -1, false, "mode 3");
    testClientFollowsHost(3, 10, false, "mode 3, key in Master1");
    if (failures) return 1;
    std::puts("announce show: ok");
    return 0;
}
