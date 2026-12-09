// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity9, protocol 25): the input owner's main menu MAIN1 in a network
// game. No SDL.
//
// rally.exe has one screen: the turn menu ONFIELD's "Hauptmenü" (1033, seg4:0B76) closes
// ONFIELD and opens MAIN1; "Weiter spielen" (1065, seg4:0753) leaves MAIN1 and the turn menu
// opens again; "Mitspieler" (1066, seg4:0804 -> seg2:51EA(0xFF)) opens SELPLAYER, a window of
// the game. In a network game MAIN1 and what it opens besides SELPLAYER (the save dialog, the
// options, the quit question) are the owner machine's own (user decision 2026-12-02: another
// machine closes MAIN1 at once; only the host saves). Their input is not shared, so the other
// machines learned neither when the owner left MAIN1 nor that he chose Mitspieler: they opened
// ONFIELD again at once (turnMenuDue) and handled the owner's next keys, meant for MAIN1's
// SELPLAYER, in that ONFIELD (run P9d_M7: a card window opened at the client only).
//
// Now the owner's machine tells the others, as an input of its stream (InputKind::MainMenu),
// when its MAIN1 chain ends: with 1066 when it opened SELPLAYER (the others open it too), with
// 0 otherwise (back in the game: ONFIELD is due again). The others hold their turn menu from
// the replayed Hauptmenü until that input, the turn's end or the loss of the owner's machine.
#pragma once

#include <utility>

namespace dtvr {

// The owner machine's side.
class MainMenuChain {
public:
    // This machine's own Hauptmenü (1033) opened MAIN1 in a network game.
    void opened() { active_ = true; }
    bool active() const { return active_; }
    // The owner chose Mitspieler (1066) in MAIN1: the chain ends with SELPLAYER; true when
    // the others must be told (the chain was open).
    bool players() { return std::exchange(active_, false); }
    // Per frame: `open` while MAIN1 or one of its own windows (save dialog, options, quit
    // question) is open. True once when the chain has ended without SELPLAYER.
    bool ended(bool open) {
        if (!active_ || open) return false;
        active_ = false;
        return true;
    }
    void reset() { active_ = false; }

private:
    bool active_ = false;
};

// Another machine's side.
class MainMenuFollow {
public:
    static constexpr int kBack = 0;     // the input's value: the owner is back in the game
    static constexpr int kPlayers = 1066; // he opened SELPLAYER (Mitspieler)

    // The owner's Hauptmenü was replayed here (MAIN1 opened and closed at once).
    void ownerOpened(int owner, int turnSerial) {
        held_ = true;
        owner_ = owner;
        turn_ = turnSerial;
    }
    // The owner's MainMenu input came: the hold ends.
    void ownerLeft() { held_ = false; }
    // Whether the turn menu waits: only for the owner and turn it was opened in (the turn
    // over ends it as well; the window resets it when the owner's machine is gone).
    bool holds(int owner, int turnSerial) const { return held_ && owner == owner_ && turnSerial == turn_; }
    void reset() { held_ = false; }

private:
    bool held_ = false;
    int owner_ = -1, turn_ = -1;
};

} // namespace dtvr
