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
    // a right click (DS:A6F2 cleared, seg8:99AC / 99DC) came before that pass.
    AnnounceCalls clicks, escapes;
    bool operator==(const BalanceProgress& o) const {
        return passes == o.passes && voice == o.voice && talk == o.talk && clicks == o.clicks && escapes == o.escapes;
    }
    bool operator!=(const BalanceProgress& o) const { return !(*this == o); }
    bool made(int32_t pass) const { return pass < passes; }
    bool valid() const { return passes >= 0 && voice.valid() && talk.valid() && clicks.valid() && escapes.valid(); }
    // The host's input before pass `pass` (false when the record no longer holds it).
    bool clickBefore(int32_t pass) const;
    bool escapeBefore(int32_t pass) const;
};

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
