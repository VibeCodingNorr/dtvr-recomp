// SPDX-License-Identifier: GPL-3.0-only
#include "music_player.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;
using namespace dtvr;
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Work, class Done> void until(Work work, Done done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done()) {
        check(std::chrono::steady_clock::now() < deadline, "audio worker timed out");
        work();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void controls() {
    MusicPack pack;
    pack.id = "test";
    for (const char* cue : kMusicCues) pack.tracks.emplace(cue, MusicTrack{{}, 60});
    MusicPlayer player({pack}, {});
    player.interrupt("i");
    check(player.cue() == "i", "intro");
    player.nextBackground();
    check(player.cue() == "g0", "first playlist entry");
    player.stream().stop();
    player.tick();
    check(player.cue() == "g0", "stop is not natural completion");
    player.interrupt("e1");
    player.returnToBackground();
    check(player.cue() == "g0", "explicit return to background");
    player.turn(6);
    check(player.cue() == "g1", "six player changes advance background");
    player.turn(6);
    check(player.cue() == "g1", "same counter cannot retrigger");
    player.setEnabled(false);
    player.tick();
    check(player.cue().empty(), "disable clears current music");
    player.setEnabled(true);
    check(player.cue() == "g2", "enabling selects a new background");
    player.nextBackground(); player.nextBackground(); player.nextBackground(); player.nextBackground();
    check(player.cue() == "g0", "playlist wraps");
    check(musicForNotice(5021) == "e2" && musicForNotice(5483) == "e8", "event mapping");
    check(musicForNotice(5141) == "e3" && musicForNotice(5101).empty(), "e3 is the drought's; Nessie has no cue");
    check(noticeEndsEvent(5101) && noticeEndsEvent(5143) && !noticeEndsEvent(600), "Nessie ends with the background too");
    check(validMusicPackId("1-gm") && !validMusicPackId("../bank"), "pack identity");
}

void decoding(const fs::path& root) {
    std::vector<std::string> issues;
    auto packs = discoverMusicPacks(root, issues);
    check(packs.size() == 5 && issues.size() == 9,
          "accept cd-hybrid and release-ogg-hybrid sets; reject incomplete, linked, corrupt, unsafe, mistimed "
          "and mislabelled packs");
    const auto release = readMusicPack(root / "release");
    check(std::abs(release.tracks.at("g0").nominalEnd - 0.62) < 1e-9,
          "a release Ogg ends at its measured music end, before the trailing silence");
    const auto hybrid = readMusicPack(root / "hybrid");
    check(std::abs(hybrid.tracks.at("g0").nominalEnd - 2.12) < 1e-9 && std::abs(hybrid.tracks.at("g1").nominalEnd - 0.12) < 1e-9,
          "a recording ends with its media, a rendering 2 s before");
    const auto levelled = readMusicPack(root / "levels");
    check(levelled.tracks.at("g3").gainDb == -6.0 && readMusicPack(root / "tone").tracks.at("g3").gainDb == 0.0,
          "a set's measured gain is read; sets without one play at 0 dB");
    const auto pack = readMusicPack(root / "tone");
    const auto track = pack.tracks.at("g0");
    MusicStream stream;
    stream.load(track);
    std::array<int16_t, 512> buffer{};
    bool audible = false;
    until([&] {
        stream.render(buffer.data(), buffer.size());
        audible |= std::any_of(buffer.begin(), buffer.end(), [](auto n) { return n != 0; });
    }, [&] { return stream.status().position > 0.025; });
    check(audible, "decoded generated tone must contain PCM");
    stream.pause(true);
    const double before = stream.status().position;
    for (int i = 0; i < 20; ++i) stream.render(buffer.data(), buffer.size());
    check(stream.status().position == before, "pause preserves exact position");
    check(std::all_of(buffer.begin(), buffer.end(), [](auto n) { return n == 0; }), "pause produces silence");
    stream.pause(false);
    stream.volume(0);
    until([&] {
        stream.render(buffer.data(), buffer.size());
        check(std::all_of(buffer.begin(), buffer.end(), [](auto n) { return n == 0; }), "mute emits silence");
    }, [&] { return stream.status().finished; });
    check(std::abs(stream.status().position - 0.12) < 0.0001, "completion uses nominal end without synth tail");
    stream.stop();
    check(!stream.status().finished, "stopping cannot emit completion");
    stream.volume(100);
    stream.load(track, 0.04);
    until([&] { stream.render(buffer.data(), buffer.size()); }, [&] { return stream.status().finished; });
    check(stream.status().error.empty(), "seek/resume decoding");
    stream.load({root / "nonexistent.ogg", 1});
    until([] {}, [&] { return !stream.status().error.empty(); });
    stream.stop();
    stream.load(track);
    until([&] { stream.render(buffer.data(), buffer.size()); }, [&] { return stream.status().finished; });
    check(stream.status().error.empty(), "decoder recovers after an error/cancellation");

    {
        auto peakOf = [&](const MusicTrack& t) {
            MusicStream s;
            s.load(t);
            int peak = 0;
            until([&] {
                s.render(buffer.data(), buffer.size());
                for (int16_t v : buffer) peak = std::max(peak, std::abs(int(v)));
            }, [&] { return s.status().finished; });
            return peak;
        };
        const int full = peakOf(track), lowered = peakOf(levelled.tracks.at("g0"));
        check(full > 1000 && std::abs(lowered * 2 - full) < full / 20, "the stream plays a cue at its gain");
    }
    MusicPlayer player(packs, {"tone", 70});
    player.interrupt("g0");
    player.choosePack("dry");
    check(player.activePack() == "tone", "pack change is deferred");
    until([&] { player.stream().render(buffer.data(), buffer.size()); }, [&] { return player.stream().status().finished; });
    player.tick();
    check(player.activePack() == "dry" && player.cue() == "g0", "natural completion applies selected pack");
    player.interrupt("e1");
    player.setFocused(false);
    const double suspended = player.stream().status().position;
    for (int i = 0; i < 10; ++i) { player.stream().render(buffer.data(), buffer.size()); player.tick(); }
    check(player.cue() == "e1" && player.stream().status().position == suspended, "focus pause retains interrupted cue");
    player.setFocused(true);
    player.returnToBackground();
    check(player.cue() == "g0", "resume remembered background");

    const auto config = root.parent_path() / "preferences/music.ini";
    std::string error;
    check(saveMusicPreferences(config, {"tone", 35}, error), "write local preferences");
    const auto restored = loadMusicPreferences(config);
    check(restored.pack == "tone" && restored.volume == 35, "restore local preferences");
}

int main(int argc, char** argv) {
    try {
        controls();
        if (argc > 1) decoding(argv[1]);
        std::cout << "Music control/stream checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
