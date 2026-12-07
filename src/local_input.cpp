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
    predicted_.reset();
    // A network game: the card window opens at once unless the cards are blocked
    // (seg2:0B08); the windows' row and offer commands answer at once as well (round
    // mp-net-parity5, predictOutcome); every other result comes with the state.
    const auto predicted = [&] {
        if (kind == CommandKind::OpenCardWindow)
            return acting >= 0 && !(g.players()[size_t(acting)].flags & kFlagCardsBlocked);
        return predictOutcome(g, kind, a, b, acting);
    };
    if (remote_) {
        if (acting < 0 || g.isComputer(acting)) return false; // not this client's to say
        const bool outcome = predicted(); // on the state before the command
        if (acting == remoteSlot_) remote_(kind, a, b); // else: another owner's input replayed here
        return outcome;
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

// RECOMP (round mp-net-parity5): rally.exe's windows act on a command's result at once: the
// town dialog's row (seg1:5583 -> Plopp02 seg1:5598 and VK_DOWN seg1:55A5, or Zaehler2
// seg1:55D0), the forced sale (seg1:57E2 -> 57F7, the unlock seg1:5857 and the two VK_BACK
// seg1:58A7 / 58BB) and the offer (seg8:714C: the investment, else the decline). Where the
// result is decided elsewhere, every window takes the outcome the command has on a copy of
// its game: the state the owner's command meets (a replayed input waits for the owner's
// point, game_window_share.cpp; a client's own one is sent from that state). These
// commands read only public state (cash, ownership, the property card mode, the offer).
// The card shop likewise (round mp-net-parity6): a purchase is refused with Zaehler2 when the
// hand holds 8 cards or the cash is below the price (seg3:4823 / 4846), else Plopp02
// (seg3:4861); a sale always plays Plopp02 (seg3:4943) and posts VK_BACK when the hand is then
// empty (seg3:4A1B..4A39). Both read the hand count, the hands (shown to all, user decision
// 2026-12-02), the cash and the shop's offer, all in a client's mirror.
// The forced sale's EndTurn (seg1:5748: refused while locked) is read off the state, as a
// trial of advanceTurn would run the player change on the copy.
bool LocalInput::predictOutcome(const Game& g, CommandKind kind, int a, int b, int acting) {
    switch (kind) {
    case CommandKind::BuyProperty: case CommandKind::SellProperty: case CommandKind::ForcedSell:
    case CommandKind::Invest: case CommandKind::BuyCard: case CommandKind::SellCard: {
        Command c;
        c.slot = acting;
        c.kind = kind;
        c.a = a;
        c.b = b;
        predicted_ = std::make_unique<Game>(g); // a copy takes none of the presentation taps
        return Authority::legality(*predicted_, c) == Rejection::None && Authority::invoke(*predicted_, c);
    }
    case CommandKind::EndTurn:
        return g.forcedSale() && g.phase() == Game::Phase::Arrived && !g.yellowCardPending() && !g.forcedSaleLocked();
    default: return false;
    }
}

} // namespace dtvr
