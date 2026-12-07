// SPDX-License-Identifier: GPL-3.0-only
#include "voice_sync.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

using namespace dtvr;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}

void put16(std::vector<uint8_t>& d, size_t o, uint32_t v) { d[o] = uint8_t(v); d[o + 1] = uint8_t(v >> 8); }
void put32(std::vector<uint8_t>& d, size_t o, uint32_t v) { put16(d, o, v & 0xFFFF); put16(d, o + 2, v >> 16); }

std::vector<uint8_t> record(const char* name, uint32_t length, std::vector<VoiceSyncEntry> entries) {
    std::vector<uint8_t> d(0xD0, 0);
    for (size_t i = 0; name[i]; ++i) d[i] = uint8_t(name[i]);
    put32(d, 0x14, length);
    for (size_t i = 0; i < entries.size(); ++i) {
        put16(d, 0x68 + 10 * i, entries[i].text);
        put32(d, 0x6A + 10 * i, entries[i].start);
        put32(d, 0x6E + 10 * i, entries[i].end);
    }
    return d;
}

} // namespace

int main() {
    std::vector<uint8_t> data = record("part01a.wav", 1100, {{40010, 0, 330}, {40011, 331, 550}, {40012, 880, 1100}});
    const auto second = record("next_b_b.wav", 500, {{42111, 0, 1091475}});
    data.insert(data.end(), second.begin(), second.end());
    const auto table = parseVoiceSync(data);
    check(table.size() == 2 && table[0].name == "part01a.wav" && table[0].length == 1100, "records");
    check(table[0].entries.size() == 10 && table[0].entries[1].text == 40011 && table[0].entries[1].end == 550, "entries");
    const VoiceSyncRecord* r = findVoiceSync(table, "PART01A.WAV");
    check(r == &table[0] && !findVoiceSync(table, "part01b.wav"), "lookup without case");
    { // the US retail dat/e/sync.dat has 139 records (German 140): any record count is valid
        std::vector<uint8_t> retail;
        for (int i = 0; i < 139; ++i) {
            const std::string name = "v" + std::to_string(i) + ".wav";
            const auto one = record(name.c_str(), 100, {{1, 0, 100}});
            retail.insert(retail.end(), one.begin(), one.end());
        }
        const auto big = parseVoiceSync(retail);
        check(big.size() == 139 && !findVoiceSync(big, "nicosia.wav"), "139 records, a voice without a record");
        SubtitleTrack track;
        track.start(nullptr, 0); // no record: no subtitle text
        check(track.poll(50) == 0 && track.shown() == 0, "no record shows no text");
    }

    // Position = ms * 11; 0 and beyond the length give no text; bounds inclusive.
    check(voiceSyncText(*r, 0) == 0, "position 0");
    check(voiceSyncText(*r, 30) == 40010, "330 bytes = end of the first entry");
    check(voiceSyncText(*r, 31) == 40011, "341 bytes");
    check(voiceSyncText(*r, 60) == 0, "660 bytes: gap");
    check(voiceSyncText(*r, 100) == 40012, "1100 bytes: last byte");
    check(voiceSyncText(*r, 101) == 0, "past the length");
    check(voiceSyncText(table[1], 40) == 42111 && voiceSyncText(table[1], 46) == 0, "end beyond length");

    // Polling: show new ids, clear after two zero polls following text, never re-show the last id.
    SubtitleTrack t;
    t.start(r, 1000);
    check(t.poll(1000) == 0, "first poll at position 0");
    check(t.poll(1010) == 40010, "first text");
    check(t.poll(1040) == 40011, "second text");
    check(t.poll(1060) == 40011, "gap: one zero poll keeps the text");
    check(t.poll(1061) == 0, "gap: second zero poll clears");
    check(t.poll(1062) == 0, "stays cleared");
    check(t.poll(1090) == 40012, "third text");
    check(t.poll(1200) == 40012 && t.poll(1201) == 0, "voice over: cleared after two zero polls");
    t.start(r, 2000); // same record again: the last id set (40012) is not shown anew
    check(t.poll(2095) == 0, "replay: id 40012 stays hidden");
    check(t.poll(2010) == 40010, "replay: another id is shown");
    t.stop();
    check(t.poll(5000) == 0, "stopped");

    { // SubtitleRule::Show (seg7:3BC1, 7BD9, seg8:8CD1 / 93E6): every change of the id at
      // once, 0 clears it, the same id shows again after a gap; the last id survives a new
      // voice of the same window (start), not the window (stop).
        SubtitleTrack s;
        s.start(r, 1000, SubtitleRule::Show);
        check(s.poll(1000) == 0, "show: position 0");
        check(s.poll(1010) == 40010, "show: first text");
        check(s.poll(1040) == 40011, "show: second text");
        check(s.poll(1060) == 0, "show: one zero poll clears");
        check(s.poll(1040) == 40011, "show: the same id again after the gap");
        check(s.poll(1200) == 0, "show: voice over clears at once");
        s.start(r, 2000, SubtitleRule::Show); // next voice of the window: last id 0 kept
        check(s.poll(2095) == 40012, "show: a new voice shows its text");
        s.start(r, 3000, SubtitleRule::Show);
        check(s.poll(3095) == 40012, "show: the same id stays (no change of the id)");
        s.stop();
        s.start(r, 4000, SubtitleRule::Show);
        check(s.poll(4095) == 40012, "show: a new window starts from 0");
    }
    { // seg1:3F46's device path (round voice-position): the played bytes, no length clamp,
      // 0 after the end; a paused voice stands still while the elapsed time runs on.
        const VoiceSyncRecord& rec = table[0];
        VoiceDevice paused{true, 400, true};
        check(voiceSyncPosition(rec, 90000, paused) == 400, "device: the bytes, not the elapsed time");
        check(voiceSyncText(rec, 90000, paused) == 40011, "device: the text at the played position");
        check(voiceSyncPlaying(rec, 90000, paused), "device: still playing while paused");
        VoiceDevice ended{true, 0, false};
        check(voiceSyncText(rec, 10, ended) == 0 && !voiceSyncPlaying(rec, 10, ended), "device: 0 after the end");
        check(voiceSyncText(rec, 40) == 40011 && voiceSyncPosition(rec, 40) == 440, "timer path: elapsed x 11");
        check(voiceSyncPosition(rec, 101) == 0, "timer path: 0 past the length");
        SubtitleTrack tr;
        tr.start(&rec, 0);
        check(tr.poll(1, VoiceDevice{true, 10, true}) == 40010, "track with the device: first text");
        check(tr.poll(5000, VoiceDevice{true, 20, true}) == 40010, "track: a long pause keeps the text");
        check(tr.poll(5020, VoiceDevice{true, 340, true}) == 40011, "track: on with the device");
    }
    bool threw = false;
    try { parseVoiceSync(std::vector<uint8_t>(0xD1, 0)); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "size not a multiple of 0xD0");
    threw = false;
    try { parseVoiceSync(std::vector<uint8_t>(0xD0, 'a')); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "unterminated name");
    check(parseVoiceSync({}).empty(), "empty file");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
