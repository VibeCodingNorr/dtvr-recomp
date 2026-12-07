// SPDX-License-Identifier: GPL-3.0-only
// The input of this machine to the authority (no SDL; docs/architecture.md "Multiplayer",
// stage A2): the game window and the terminal mode send their players' commands here.
// In local play every human slot and every computer belongs to kHostClient.
#pragma once

#include "authority.hpp"

#include <functional>
#include <memory>

namespace dtvr {

class LocalInput {
public:
    explicit LocalInput(Authority& authority) : authority_(authority) {}

    // A command of this machine for the acting slot (DS:94E2) at the current revision.
    CommandResult submit(CommandKind kind, int a = 0, int b = -1);
    // The window's call with its old result. While a human acts (and for the takeover and
    // the demo end) it is a command: true when it was accepted and the Game method returned
    // true. While the computer drives the acting slot the same call comes from a computer's
    // replay in an original window (the card press seg3:4161, the town plan seg1:49D4, the
    // shop seg3:4266, the forced sale seg1:50D1, the offer's and STAT's timeout seg6:0FB4):
    // a clock step of the host (Authority::clock, ClockKind::ComputerCall).
    bool act(CommandKind kind, int a = 0, int b = -1);

    Authority& authority() { return authority_; }
    // A network client's window (stage B4b): commands of its own slot go to the host
    // through `send`; nothing is applied here (the mirror follows the host). Other slots'
    // inputs are not sent: the window replays their owner's input (recomp, protocol 11), and
    // at the host a network player's slot's commands come from his machine alone.
    void setRemote(std::function<void(CommandKind, int, int)> send, int slot) {
        remote_ = std::move(send);
        remoteSlot_ = slot;
    }
    bool remote() const { return bool(remote_); }
    // The game after the last act() as the outcome was predicted where the command is decided
    // elsewhere (predictOutcome: a row, a forced sale, an investment, a card bought or sold);
    // nullptr when act() decided here, or predicted without a copy.
    const Game* predicted() const { return predicted_.get(); }

private:
    Authority& authority_;
    uint64_t nextId_ = 1;
    std::function<void(CommandKind, int, int)> remote_;
    int remoteSlot_ = -1;
    std::unique_ptr<Game> predicted_;
    bool predictOutcome(const Game& g, CommandKind kind, int a, int b, int acting);
};

} // namespace dtvr
