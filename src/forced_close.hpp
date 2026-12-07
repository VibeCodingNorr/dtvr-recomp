// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity7, no SDL): a network game's forced sale (seg1:4E39) that a
// window closed on a predicted EndTurn (LocalInput::predictOutcome: rally.exe's dialog closes
// on the command's result at once, seg1:5748). The game keeps the forced sale until the
// owner's EndTurn has reached the host and its state the window, so the window does not open
// it again meanwhile. Should the host refuse that EndTurn (a revision gone stale, a state the
// prediction did not see), the forced sale still stands once the window's state includes the
// command's answer: then the guard ends and the dialog opens again, as the game demands.
//  - the owner's machine knows its command's answer (NetClientSession::result);
//  - every other window learns the revision after the owner's input with the owner's
//    InputDone (protocol 11), which comes after the replayed close and after his commands.
#pragma once

#include <cstdint>

namespace dtvr {

class ForcedClose {
public:
    // The window closed the forced sale of turn `turn`; `command` this machine's EndTurn id
    // (0: another owner's input replayed here, or a local game).
    void close(int turn, uint64_t command) {
        turn_ = turn;
        command_ = command;
        doneRevision_ = 0;
    }
    // The owner's InputDone with the host's revision after his commands.
    void ownerDone(uint64_t revision) {
        if (turn_ >= 0 && revision > doneRevision_) doneRevision_ = revision;
    }
    uint64_t command() const { return command_; }
    // Once per frame. `forcedSale` / `turn`: the window's game; `revision`: the revision of the
    // window's state; `ownAnswered` / `ownDone`: this machine's EndTurn has its answer, and it
    // ended the turn (accepted with the rule's true).
    void update(bool forcedSale, int turn, uint64_t revision, bool ownAnswered, bool ownDone) {
        if (!forcedSale) { // ended (or none): nothing to guard
            reset();
            return;
        }
        if (turn_ < 0 || turn != turn_) return;
        const bool refusedHere = command_ && ownAnswered && !ownDone;
        const bool refusedThere = !command_ && doneRevision_ && revision >= doneRevision_;
        if (refusedHere || refusedThere) reset();
    }
    // The window must not open the forced sale of `turn` again.
    bool holds(int turn) const { return turn_ >= 0 && turn == turn_; }

private:
    void reset() {
        turn_ = -1;
        command_ = 0;
        doneRevision_ = 0;
    }
    int turn_ = -1;
    uint64_t command_ = 0;
    uint64_t doneRevision_ = 0;
};

} // namespace dtvr
