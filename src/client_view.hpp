// SPDX-License-Identifier: GPL-3.0-only
// What a network client's window does with the host's messages (no SDL; recomp, user decision
// 2026-12-01: the host waits only for the acting player, others' presentations block nobody).
#pragma once

namespace dtvr::client_view {

// The player a shown message waits for (DS:94E2 of seg6:0FB4: a computer's or another
// machine's player's closes by itself). rally.exe: the sleeper's candidate, else the current
// player. A network client (ownSlot >= 0): a message keeps its maker (Notice::actor), so a
// message of another player's turn still shown in the client's own turn closes by itself.
inline int askedPlayer(int candidate, int actor, int current, int ownSlot) {
    if (candidate >= 0) return candidate;
    if (ownSlot >= 0 && actor >= 0) return actor;
    return current;
}

// An investment offer (texts 5321 / 5401 + random(2), seg8:6FBF) opens its window at a
// network client only when it was made for the client's own player (its actor, else the
// current player); a computer's offer declines by the timeout at the host (seg6:0FB4 ->
// seg8:73B9 / 714C) and another human's is his. Local play: always (ownSlot < 0).
inline bool offerShown(int actor, int current, int ownSlot) {
    if (ownSlot < 0) return true;
    return (actor >= 0 ? actor : current) == ownSlot;
}

} // namespace dtvr::client_view
