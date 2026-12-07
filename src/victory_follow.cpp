// SPDX-License-Identifier: GPL-3.0-only
#include "victory_follow.hpp"

namespace dtvr {
namespace {

bool ask(AnnounceCalls& own, const AnnounceCalls* host, const std::function<bool()>& device) {
    bool v = false;
    if (!host || !host->answer(own.calls, v)) v = device ? device() : false;
    own.record(v);
    return v;
}

} // namespace

VictoryAnswers victoryPass(VictoryProgress& own, const VictoryProgress* host, const VictoryDevice& device) {
    VictoryAnswers a;
    a.talking = ask(own.talk, host ? &host->talk : nullptr, device.talking); // seg7:7BFF
    a.cue = ask(own.cue, host ? &host->cue : nullptr, device.cue);           // seg7:7C20
    if (!a.cue) a.playing = ask(own.playing, host ? &host->playing : nullptr, device.playing); // seg7:7C2C
    ++own.passes;
    return a;
}

} // namespace dtvr
