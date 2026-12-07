// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game, round mp-net-parity3): the victory SIEG of a network client follows
// the host window's show pass by pass (no SDL). rally.exe has one screen; each pass of its
// loop (seg7:7BCD..7D6E) asks the voice device of SIEG.WAV whether the speaker talks
// (seg1:4071 at seg7:7BFF: record 10 to frame 0, countdown 2), whether a cue is due
// (seg1:414C at seg7:7C20) and, only when none is, whether the voice still plays (seg1:3E64
// at seg7:7C2C; a cue or the voice's end sets record 10 to frame 1, countdown 2). A client's
// own device answers at other passes, so its speaker would stand differently (as the year
// balance's show master, tester run PF_Y). Every window records the answers in call order;
// a following client takes the host's (its own device only for a call the record no longer
// holds) and makes no pass the host has not made.
#pragma once

#include "announce_show.hpp" // AnnounceCalls

#include <cstdint>
#include <functional>

namespace dtvr {

struct VictoryProgress {
    int32_t passes = 0; // the passes the loop has made ([bp-0x4])
    AnnounceCalls talk, cue, playing;
    bool operator==(const VictoryProgress& o) const {
        return passes == o.passes && talk == o.talk && cue == o.cue && playing == o.playing;
    }
    bool operator!=(const VictoryProgress& o) const { return !(*this == o); }
    bool made(int32_t pass) const { return pass < passes; }
    bool valid() const { return passes >= 0 && talk.valid() && cue.valid() && playing.valid(); }
};

struct VictoryAnswers {
    bool talking = false, cue = false, playing = true;
};

// The device questions of one pass in rally.exe's order, each the host's answer when
// following and still known, else `device`'s; every answer is recorded in `own`, and the
// pass is counted.
struct VictoryDevice {
    std::function<bool()> talking, cue, playing;
};
VictoryAnswers victoryPass(VictoryProgress& own, const VictoryProgress* host, const VictoryDevice& device);

} // namespace dtvr
