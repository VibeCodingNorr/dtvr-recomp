// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity12, protocol 28; user decision 2026-12-09): the input owner's
// main menu MAIN1 and what it opens, shown on every machine of a network game. No SDL.
//
// rally.exe has one screen: the turn menu ONFIELD's "Hauptmenü" (1033, seg4:0B76) opens MAIN1;
// its "Spiel speichern" (1062, seg4:07B8) closes it and runs the save dialog seg8:B157(1), its
// "Optionen" (1063, seg4:07E0) the options window seg1:ACDA, its "Rallye beenden" (1064,
// seg4:082B) the quit question seg4:0EDF, whose No opens MAIN1 again (seg4:0851, seg5:5214
// with DS:9EDE); after the save dialog and the options ONFIELD opens again (seg2:068F at
// seg4:07D8 / 07FB). The main window's Q asks the same question (seg4:0259 -> 0EDF).
//
// The user decided (2026-12-09) that while the owner — the player whose input is taken, on
// the machine that opened MAIN1 — is in these windows, every other machine shows the same
// windows with the same content (selection, slot, focus ...), to look at only. The owner's
// input reaches them like any of his window input (protocol 11, game_window_share.cpp) and
// they play it in the same windows, without the owner's local effects: no save file is written
// (only the host saves: a client's MAIN1 grays "Spiel speichern" and "Neues Spiel"), no option
// changes this machine's settings (options are each machine's own, user decision 2026-12-02),
// and the question's Yes leaves no game here (the owner leaves it). What the owner's machine
// alone knows comes with his input: his eight switches (InputMessage::options), whether his
// machine is the host (fromHost: MAIN1's grayed items) and the host's save slot labels
// (InputKind::SaveLabels). This replaces the provisional rule of protocol 25 (the others closed
// MAIN1 and held their turn menu until the owner was back).
#pragma once

#include <utility>

namespace dtvr {

// Another machine's view of the owner's windows.
class OwnerWindows {
public:
    // A replayed input of `owner` opened MAIN1 (Hauptmenü) or his quit question (Q, 1064).
    void opened(int owner) { owner_ = owner; }
    void questionAsked(int owner, bool reopensMain) {
        owner_ = owner;
        question_ = true;
        reopensMain_ = reopensMain;
    }
    bool viewing() const { return owner_ >= 0; }
    int owner() const { return owner_; }
    // The owner's quit question is shown here (text 700), answered by his input only.
    bool question() const { return question_; }
    // His answer, replayed: true when MAIN1 opens again (No to the question of 1064).
    bool answered(bool yes) {
        question_ = false;
        return !yes && std::exchange(reopensMain_, false);
    }
    // Per frame: `open` while MAIN1, the save dialog or the options are open; with none of
    // them and no question his windows are gone.
    void update(bool open) {
        if (!open && !question_) reset();
    }
    // A network player's connection is gone (`lostSlots`, one bit per slot): his windows
    // go with his machine.
    bool lostWith(unsigned lostSlots) const { return owner_ >= 0 && ((lostSlots >> owner_) & 1u) != 0; }
    void reset() {
        owner_ = -1;
        question_ = reopensMain_ = false;
    }

private:
    int owner_ = -1;
    bool question_ = false, reopensMain_ = false;
};

// The main window's keys 1-4 (seg4:018B -> seg6:0DA0(key - '1', 1)): seg6:0DB7 stores DS:1642 =
// n (the pause factor's index, saved as [Setup] Pause at seg6:0EBF) and seg6:0E11 plays the memo
// 0x23 + n (MEMO01-04, sound ids 35-38: seg6:0DFD for 0, 0DCA / 0DDB / 0DEC for 1-3) on channel
// 0; nothing is drawn. Round mp-net-parity13: the owner's key replayed on another machine plays
// his memo there as on the one screen, but sets no pause of that machine (settings are each
// machine's own, user decision 2026-12-02). `key` is the character code '1'-'4'.
struct PauseKey {
    int pause = 0;
    int memo = 35;
    bool setsPause = true;
};
inline PauseKey pauseKey(int key, bool replayed) {
    PauseKey k;
    k.pause = key >= '1' && key <= '4' ? key - '1' : 0;
    k.memo = 35 + k.pause;
    k.setsPause = !replayed;
    return k;
}

// RECOMP (round mp-net-parity13): this machine's own quit question in a network game (a desktop
// close, Alt+F4, the recomp menu's Beenden; not the owner's Q / 1064, which are shared) stands
// apart from the shared windows (GameScreen::ownQuestion): it is drawn over them, takes this
// machine's input first and never an owner's replayed input, and the shared message queue (the
// owner's question 700, the game's messages, their closing by the host) goes on beneath it.
// In a single-machine game it stays the message window's question as before.
inline bool ownQuestionApart(bool networkGame, bool shared) { return networkGame && !shared; }
inline bool ownQuestionTakes(bool ownQuestionOpen, bool replayed) { return ownQuestionOpen && !replayed; }

} // namespace dtvr
