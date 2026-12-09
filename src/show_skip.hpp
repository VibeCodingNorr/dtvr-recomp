// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game, protocol 30; no SDL): who may skip the shows. rally.exe has one
// screen: the shows' windows clear DS:94C4 in their WM_CREATE (ZIEL seg7:4DD7, SIEG seg7:805C,
// BILANZ seg8:9A5E; input_filter.hpp), so seg1:00D2 filters nothing while they run and every
// human's key or click reaches them: ZIEL (finish and stage announcement) takes Escape, Space
// and Return as WM_KEYDOWN (seg7:4D0A) and WM_LBUTTONDOWN (seg7:4D35), both clear DS:A29C;
// SIEG the same while DS:9CDE is set (seg7:7DEA / 7E16, DestroyWindow); BILANZ goes on with
// Return / Space (seg8:99BA -> 99CA) or a left click (seg8:99D3), Escape (seg8:99AC) or the
// right button (seg8:99DC) clear DS:A6F2.
//
// User decision 2026-12-09 (replaces 2026-12-01's "only the host skips"): in a network game
// the host and the input owner (the player seg1:00D2 asks, GameWindow::sharedOwner) skip, for
// every machine; the other clients' input on a show does nothing. A client owner's key goes to
// the host as InputKind::ShowSkip; the host's window takes it as his key while the same show
// still runs (showSkipApplies) and its ShowState ends or advances the show at every client.
#pragma once

#include <cstdint>

namespace dtvr {

enum class SkipShow : int32_t { Announcement, Finish, Balance, Victory };
constexpr int32_t kSkipShows = 4;

// A ShowSkip input's fields: a key (`key` ≠ 0, no button) or a button (`button` 1..5, `key` 0),
// the show and its count (≥ 0).
inline bool showSkipValid(int32_t key, uint8_t button, int32_t show, int32_t serial) {
    return show >= 0 && show < kSkipShows && serial >= 0 && ((key != 0) != (button != 0)) && button <= 5;
}

// The host's window takes a client owner's ShowSkip only while the show he pressed on still
// runs there (`active`, its count `serial`): a key that arrives after the show's end would
// otherwise reach the window that came next (the turn menu, a message).
inline bool showSkipApplies(int32_t show, int32_t serial, int32_t hostShow, bool hostActive, int32_t hostSerial) {
    return show == hostShow && hostActive && serial == hostSerial;
}

} // namespace dtvr
