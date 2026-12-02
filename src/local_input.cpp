// SPDX-License-Identifier: GPL-3.0-only
#include "local_input.hpp"

namespace dtvr {

CommandResult LocalInput::submit(CommandKind kind, int a, int b) {
    Command c;
    c.session = authority_.session();
    c.id = nextId_++;
    c.expectedRevision = authority_.revision();
    c.client = kHostClient;
    c.slot = Authority::actingSlot(authority_.game());
    c.kind = kind;
    c.a = a;
    c.b = b;
    return authority_.submit(c);
}

bool LocalInput::act(CommandKind kind, int a, int b) {
    const Game& g = authority_.game();
    const int acting = Authority::actingSlot(g);
    // A network game: the card window opens at once unless the cards are blocked
    // (seg2:0B08); every other result of a command sent elsewhere comes with the state.
    const auto predicted = [&] {
        return kind == CommandKind::OpenCardWindow && acting >= 0
               && !(g.players()[size_t(acting)].flags & kFlagCardsBlocked);
    };
    if (remote_) {
        if (acting < 0 || g.isComputer(acting)) return false; // not this client's to say
        if (acting != remoteSlot_) return predicted(); // recomp: another owner's input replayed here
        remote_(kind, a, b);
        return predicted();
    }
    // Recomp: at the host, a network player's input replayed in this window (his own command
    // reached the authority from his machine): nothing is sent, the window goes on as his.
    if (acting >= 0 && acting < kPlayerSlots && authority_.control(acting).controller == Controller::RemoteHuman)
        return predicted();
    const bool escape = kind == CommandKind::TakeOverComputer || kind == CommandKind::RequestDemoEnd;
    if (!escape && g.isComputer(Authority::actingSlot(g))) {
        return authority_.clock(ClockStep{ClockKind::ComputerCall, kind, a, b}).result != 0;
    }
    const CommandResult r = submit(kind, a, b);
    return r.accepted && r.ruleResult;
}

} // namespace dtvr
