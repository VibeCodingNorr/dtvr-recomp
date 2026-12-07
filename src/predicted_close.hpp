// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (rounds mp-net-parity7 / parity8, no SDL): a window of a network game that closed on
// a predicted command (LocalInput::predictOutcome: rally.exe's windows act on the command's
// result at once). Two use it:
//  - the forced sale (seg1:4E39), closed on its predicted EndTurn (seg1:5748);
//  - the investment offer (seg8:714C), closed on the predicted Invest or its decline.
// The game keeps the window's cause (the forced sale, the offer) until the owner's command has
// reached the host and its state the window, so the window does not open it again meanwhile.
// Should the host refuse that command (a revision gone stale, a state the prediction did not
// see), the cause still stands once the window's state includes the command's answer: then
// the guard ends and the window opens again, as the game demands.
//  - the owner's machine knows its command's answer (NetClientSession::result);
//  - every other window learns the revision after the owner's input with the owner's
//    InputDone (protocol 11), which comes after the replayed close and after his commands.
#pragma once

#include <cstdint>

namespace dtvr {

class PredictedClose {
public:
    // The window closed the cause of turn `turn`; `command` this machine's last command id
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
    // Once per frame. `stands` / `turn`: the window's game still has the cause in turn `turn`;
    // `revision`: the revision of the window's state; `ownAnswered` / `ownDone`: this machine's
    // command has its answer, and it removed the cause (accepted with the rule's true).
    void update(bool stands, int turn, uint64_t revision, bool ownAnswered, bool ownDone) {
        if (!stands) { // ended (or none): nothing to guard
            reset();
            return;
        }
        if (turn_ < 0 || turn != turn_) return;
        const bool refusedHere = command_ && ownAnswered && !ownDone;
        const bool refusedThere = !command_ && doneRevision_ && revision >= doneRevision_;
        if (refusedHere || refusedThere) reset();
    }
    // The window must not open the cause of `turn` again.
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
