// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity3): a network client's victory takes the host's voice device
// answers (seg1:4071 / 414C / 3E64 at seg7:7BFF / 7C20 / 7C2C) and makes the same passes
// with the same speaker.
#include "finale_scenes.hpp"
#include "victory_follow.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}
#define CHECK(x) check((x), #x)

// A voice device whose voice lasts `length` passes, talking in stretches and cueing twice;
// `shift` passes late (another machine's device).
struct Device {
    int pass = 0, shift = 0, length = 600;
    int talkAsked = 0, cueAsked = 0, playingAsked = 0;
    VictoryDevice functions() {
        VictoryDevice d;
        d.talking = [this] { ++talkAsked; return ((pass - shift) / 17) % 3 == 1; };
        d.cue = [this] { ++cueAsked; return pass - shift == 150 || pass - shift == 400; };
        d.playing = [this] { ++playingAsked; return pass - shift < length; };
        return d;
    }
};

struct Frame {
    int index, countdown;
    bool operator==(const Frame& o) const { return index == o.index && countdown == o.countdown; }
};

// `passes` passes of the scene; `host` follows when set (no pass ahead of it).
std::vector<Frame> show(Device& d, VictoryProgress& own, const VictoryProgress* host, int passes) {
    VictoryScene scene(0, 40);
    std::vector<Frame> frames;
    const VictoryDevice device = d.functions();
    for (d.pass = 0; d.pass < passes; ++d.pass) {
        if (host && !host->made(own.passes)) break;
        const VictoryAnswers a = victoryPass(own, host, device);
        scene.pass(a.talking, a.cue, a.playing);
        const SceneTrack& speaker = scene.track(VictoryScene::kSpeaker);
        frames.push_back({speaker.index, speaker.countdown});
    }
    return frames;
}

} // namespace

int main() {
    Device hostDevice, clientDevice, lone;
    clientDevice.shift = lone.shift = 7;
    VictoryProgress hostRecord, alone, followed;
    const std::vector<Frame> host = show(hostDevice, hostRecord, nullptr, 700);
    CHECK(hostRecord.passes == 700 && hostRecord.valid());
    // The voice's end is asked only when no cue is due (seg7:7C28 jumps over seg7:7C2C).
    CHECK(hostDevice.talkAsked == 700 && hostDevice.cueAsked == 700 && hostDevice.playingAsked == 698);
    CHECK(hostRecord.playing.calls == 698);
    // With its own device the client's speaker stands differently.
    CHECK(show(lone, alone, nullptr, 700) != host);
    // Following: the same speaker pass by pass, its own device never asked.
    CHECK(show(clientDevice, followed, &hostRecord, 2000) == host);
    CHECK(followed == hostRecord);
    CHECK(clientDevice.talkAsked == 0 && clientDevice.cueAsked == 0 && clientDevice.playingAsked == 0);
    // A follower behind the record's oldest answer asks its own device.
    VictoryProgress partial = hostRecord, mine;
    partial.talk.base = partial.talk.calls - 1;
    partial.talk.baseValue = false;
    partial.talk.toggles.clear();
    Device own;
    show(own, mine, &partial, 10);
    CHECK(own.talkAsked == 10 && own.cueAsked == 0);
    // No pass before the host's first one.
    VictoryProgress none, waiting;
    Device idle;
    CHECK(show(idle, waiting, &none, 10).empty() && waiting.passes == 0);

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("victory_follow_test: OK");
    return failures != 0;
}
