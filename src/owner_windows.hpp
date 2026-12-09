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

} // namespace dtvr
