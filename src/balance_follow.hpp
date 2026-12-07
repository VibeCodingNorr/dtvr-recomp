// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game, round mp-net-parity2): the year balance BILANZ of a network client
// follows the host window's show pass by pass (no SDL). rally.exe has one screen; its loop
// (players' part seg8:8CC5..9258, closing part seg8:93CF..9842) asks the voice device
// whether the voice still plays (seg1:3E64 at seg8:8D03 / 8D65 / 8DC8 / 8E85 / 8FE2 and
// 9408 / 943B / 956A / 965B) and whether it talks (seg1:4071 at seg8:8D2B / 9408): the
// show master's poses and the states' exits. A client's own device answers at other
// passes, so its show master stood differently (tester run PF_Y). Every window records the
// answers in call order and the host's Enter / Escape before the pass they came before;
// a following client takes the host's, its own device only for a call the record no
// longer holds, and makes no pass the host has not made.
#pragma once

#include "announce_show.hpp" // AnnounceCalls
#include "balance_players.hpp"

#include <cstdint>

namespace dtvr {

struct BalanceProgress {
    int32_t passes = 0;  // the passes the loop has made
    AnnounceCalls voice; // seg1:3E64: the voice still plays
    AnnounceCalls talk;  // seg1:4071: inside a sync.dat talk interval
    // One call per pass: Enter / Space / a left click (DS:8D5C, seg8:99BA / 99D3) or Escape /
    // a right click (DS:A6F2 cleared, seg8:99AC / 99DC) came before that pass (BalanceInput:
    // a click before the pass's first Escape, that Escape, an input after it; protocol 19).
    AnnounceCalls clicks, escapes, ends;
    bool operator==(const BalanceProgress& o) const {
        return passes == o.passes && voice == o.voice && talk == o.talk && clicks == o.clicks && escapes == o.escapes
               && ends == o.ends;
    }
    bool operator!=(const BalanceProgress& o) const { return !(*this == o); }
    bool made(int32_t pass) const { return pass < passes; }
    bool valid() const {
        return passes >= 0 && voice.valid() && talk.valid() && clicks.valid() && escapes.valid() && ends.valid();
    }
    // The host's input before pass `pass` (false when the record no longer holds it).
    bool clickBefore(int32_t pass) const;
    bool escapeBefore(int32_t pass) const;
    bool endBefore(int32_t pass) const;
};

// RECOMP (round mp-net-parity3): the input between two passes in the order it matters. In
// BILANZ's pump (seg8:99AC..99DC) a click sets DS:8D5C, the first Escape leaves the players'
// part (DS:A6F2 = 0 -> seg8:925C) and any input in the closing part ends the show
// (seg8:984E / 986C); so a click before the Escape, the Escape and an input after it (or any
// input in the closing part, `closing`) are what a pass's input can be. Two flags lost the
// order: Escape then a click ended the host's show, a client replaying click then Escape
// went on to the closing part.
struct BalanceInput {
    bool click = false, escape = false, end = false;
    void clicked() { (escape ? end : click) = true; }
    void escaped(bool closing) { (escape || closing ? end : escape) = true; }
    void record(BalanceProgress& p) const {
        p.clicks.record(click);
        p.escapes.record(escape);
        p.ends.record(end);
    }
};
// A following client's replay of the host's input before pass `pass`, in that order (`click`
// for the ending input: in the closing part a click ends it as an Escape does).
template <class Click, class Escape> void replayBalanceInput(const BalanceProgress& host, int32_t pass, Click click, Escape escape) {
    if (host.clickBefore(pass)) click();
    if (host.escapeBefore(pass)) escape();
    if (host.endBefore(pass)) click();
}

// The device questions of one pass: the host's answer when following and still known,
// else the window's own device; every answer is recorded in `own`. The rest goes to `device`.
class BalanceFollowIo : public BalancePlayers::Io {
public:
    BalanceFollowIo(BalancePlayers::Io& device, BalanceProgress& own, const BalanceProgress* host)
        : device_(device), own_(own), host_(host) {}
    bool voicePlaying() override;
    bool talking() override;
    bool noHuman() override { return device_.noHuman(); }
    void stopVoice() override { device_.stopVoice(); }
    void playVoice(const std::string& name) override { device_.playVoice(name); }
    void playHebel() override { device_.playHebel(); }
    int announce(size_t index) override { return device_.announce(index); }
    void spoken(size_t index) override { device_.spoken(index); }
    int close() override { return device_.close(); }

private:
    BalancePlayers::Io& device_;
    BalanceProgress& own_;
    const BalanceProgress* host_;
};

} // namespace dtvr
