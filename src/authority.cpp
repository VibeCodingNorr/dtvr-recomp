// SPDX-License-Identifier: GPL-3.0-only
#include "authority.hpp"

#include <algorithm>

namespace dtvr {

namespace {

bool humanControl(Controller c) { return c == Controller::LocalHuman || c == Controller::RemoteHuman; }

SlotControl humanOf(int client) {
    return {client == kHostClient ? Controller::LocalHuman : Controller::RemoteHuman, client};
}

bool flag(int v) { return v == 0 || v == 1; }
bool handSlot(int v) { return v >= 0 && v < 8; }
bool entry(int v) { return v >= 0 && v < 10; }

// Game methods whose `false` means that nothing changed (only the viewer log
// messages_ is cleared): read in game.cpp, game_cards.cpp, game_ai.cpp, game_risiko.cpp
// and game_statement.cpp. The others may change the state and still return false:
// step (a stop at a barrier or obstacle, the card question, game.cpp:300-350),
// pressReturn (Return's effects run before the arrival test, game.cpp:445-454), endTurn
// (follow-up steps and the forced sale's start, game.cpp:649-664), answerObstacle (No
// stops the vehicle, game.cpp:265-269), playCard and openCardWindow (blocked cards: text
// 1020 + random(2), game_cards.cpp:18-28 / 88). A step that changes nothing is refused all
// the same (Game::stepRefusedQuietly). declineInvestment returns nothing (always true).
bool unchangedWhenRefused(CommandKind kind) {
    switch (kind) {
    case CommandKind::Step: case CommandKind::PressReturn: case CommandKind::EndTurn:
    case CommandKind::AnswerObstacle: case CommandKind::PlayCard: case CommandKind::OpenCardWindow:
        return false;
    default:
        return true;
    }
}

// The commands whose Game method clears the viewer log (messages_) before any of its
// checks: refused for its phase before the call, the log is cleared as it would have
// been (game.cpp roll, step, pressReturn, endTurn, discardForCard, buy / sellProperty,
// forcedSell; game_cards.cpp playCard, buy / sellCard, invest).
bool clearsLog(CommandKind kind) {
    switch (kind) {
    case CommandKind::Roll: case CommandKind::Step: case CommandKind::PressReturn: case CommandKind::EndTurn:
    case CommandKind::DiscardForCard: case CommandKind::PlayCard: case CommandKind::Invest:
    case CommandKind::BuyProperty: case CommandKind::SellProperty: case CommandKind::ForcedSell:
    case CommandKind::BuyCard: case CommandKind::SellCard:
        return true;
    default:
        return false;
    }
}

bool hostOnly(CommandKind kind) {
    return kind == CommandKind::SwitchDriver || kind == CommandKind::TakeOverComputer
           || kind == CommandKind::RequestDemoEnd;
}

} // namespace

const char* rejectionName(Rejection r) {
    switch (r) {
    case Rejection::None: return "None";
    case Rejection::WrongSession: return "WrongSession";
    case Rejection::Duplicate: return "Duplicate";
    case Rejection::OldId: return "OldId";
    case Rejection::HostOnly: return "HostOnly";
    case Rejection::NoHostView: return "NoHostView";
    case Rejection::StaleRevision: return "StaleRevision";
    case Rejection::BadSlot: return "BadSlot";
    case Rejection::NotYourTurn: return "NotYourTurn";
    case Rejection::NotOwner: return "NotOwner";
    case Rejection::ComputerTurn: return "ComputerTurn";
    case Rejection::WrongPhase: return "WrongPhase";
    case Rejection::BadArgument: return "BadArgument";
    case Rejection::NetworkRule: return "NetworkRule";
    case Rejection::RefusedByRules: return "RefusedByRules";
    }
    return "?";
}

Authority::Authority(Game& game, uint32_t session) : game_(game), session_(session) { resetControls(); }

void Authority::resetControls() {
    readRules();
    for (int p = 0; p < kPlayerSlots; ++p) {
        int status = game_.players()[size_t(p)].status;
        // Under Steuerlos the driver's own status waits in DS:10 (Game::steerlessSavedStatus).
        if (p == game_.currentPlayer() && game_.steerlessSavedStatus() != 0) status = game_.steerlessSavedStatus();
        controls_[size_t(p)] = status == 0 ? SlotControl{} : status == 2 ? SlotControl{Controller::Computer, kHostClient}
                                                                          : humanOf(kHostClient);
    }
}

bool Authority::assignRemote(int slot, int client) {
    if (slot < 0 || slot >= kPlayerSlots || client <= kHostClient || !humanControl(controls_[size_t(slot)].controller))
        return false;
    controls_[size_t(slot)] = humanOf(client);
    return true;
}

bool Authority::assignComputer(int slot) {
    if (slot < 0 || slot >= kPlayerSlots || !humanControl(controls_[size_t(slot)].controller)) return false;
    if (!game_.setComputer(slot, true)) return false;
    controls_[size_t(slot)] = SlotControl{Controller::Computer, kHostClient};
    ++revision_;
    return true;
}

bool Authority::assignLocal(int slot) {
    if (slot < 0 || slot >= kPlayerSlots || !humanControl(controls_[size_t(slot)].controller)) return false;
    controls_[size_t(slot)] = humanOf(kHostClient);
    return true;
}

int Authority::actingSlot(const Game& game) { return game.escapePlayer(); }

Rejection Authority::senderCheck(const Command& command) const {
    if (command.slot < 0 || command.slot >= kPlayerSlots) return Rejection::BadSlot;
    if (command.slot != actingSlot(game_)) return Rejection::NotYourTurn;
    if (hostOnly(command.kind) && command.client != kHostClient) return Rejection::HostOnly;
    if (network_ && hostOnly(command.kind)) return Rejection::NetworkRule; // no takeover, no Mitspieler
    const SlotControl& c = controls_[size_t(command.slot)];
    if (command.kind == CommandKind::TakeOverComputer || command.kind == CommandKind::RequestDemoEnd) {
        // seg1:01D7: Escape / the right button of the machine the computer plays on.
        if (c.controller != Controller::Computer || c.client != command.client) return Rejection::NotOwner;
        return Rejection::None;
    }
    // Mitspieler (MAIN1 of the acting human's turn menu): the host decides for any slot.
    if (command.kind == CommandKind::SwitchDriver) {
        if (!humanControl(c.controller)) return Rejection::NotOwner;
    } else if (!humanControl(c.controller) || c.client != command.client) {
        return Rejection::NotOwner;
    }
    // seg1:00D2 drops a human's keys and buttons while the status byte of DS:94E2 is 2,
    // which includes a human's drive under Steuerlos (seg2:0A2F) (src/input_filter.hpp).
    if (game_.isComputer(command.slot)) return Rejection::ComputerTurn;
    return Rejection::None;
}

Rejection Authority::legality(const Game& g, const Command& c) {
    using K = CommandKind;
    const Game::Phase phase = g.phase();
    auto need = [](bool ok) { return ok ? Rejection::None : Rejection::WrongPhase; };
    auto arg = [](bool ok, Rejection then) { return ok ? then : Rejection::BadArgument; };
    switch (c.kind) {
    case K::Roll: return need(phase == Game::Phase::Roll && !g.spinPending());          // game.cpp:223
    case K::CancelRoll: return arg(flag(c.a), need(g.rollCancellable()));               // game.cpp:251
    case K::Step:                                                                       // game.cpp:284
        return arg(c.a >= 1 && c.a <= 4, need(phase == Game::Phase::Move && g.obstacleQuestion().card < 0));
    case K::PressReturn: // game.cpp:446-449: the last field and Flugzeug's Return settle first
        return arg(flag(c.a), need(phase == Game::Phase::Roll || phase == Game::Phase::Move
                                   || g.lastFieldPending() || g.flightReturnPending()));
    case K::EndTurn: return need(phase == Game::Phase::Arrived && !g.yellowCardPending()); // game.cpp:651
    case K::AnswerObstacle: return arg(flag(c.a), need(g.obstacleQuestion().card >= 0)); // game.cpp:262
    case K::DiscardForCard: return arg(handSlot(c.a), need(g.yellowCardPending()));     // game.cpp:640
    case K::PlayCard: // game_cards.cpp:73-77; b: a player, a direction 1..4 or a town (-1: none)
        return arg(handSlot(c.a) && c.b >= -1 && c.b < std::max<int>(kPlayerSlots, int(g.economy().townCount())),
                   need(!g.spinPending()
                                       && (phase == Game::Phase::Roll || phase == Game::Phase::Arrived)));
    case K::OpenCardWindow:
        // The window asks only from ONFIELD (game_window.cpp:461), which opens at the turn
        // start and never after the spin (seg4:0B76, game_ai.cpp:20-22): phase Roll.
        return need(phase == Game::Phase::Roll && !g.spinPending());
    case K::Invest: case K::DeclineInvestment: return need(g.investmentOffer() != EventKind::None);
    case K::BuyProperty: case K::SellProperty:                                          // game.cpp:129 / 179
        return arg(entry(c.a), need(phase == Game::Phase::Arrived));
    case K::ForcedSell:                                                                 // game.cpp:683
        return arg(c.a >= 0 && size_t(c.a) < g.economy().townCount() && entry(c.b), need(g.forcedSale()));
    case K::BuyCard: return arg(c.a >= 0 && c.a < kCardTypes, need(g.atCardField()));   // game_cards.cpp:320
    case K::SellCard: return arg(handSlot(c.a), need(g.atCardField()));                 // game_cards.cpp:340
    case K::SwitchDriver:                                                               // game_ai.cpp:23
        return arg(c.a >= 0 && c.a < kPlayerSlots, need(phase == Game::Phase::Roll && !g.spinPending()));
    case K::RisikoPress: case K::RisikoStop: return need(phase == Game::Phase::Risiko); // game_risiko.cpp:76
    case K::CloseStatement: return need(phase == Game::Phase::Statement);               // game_statement.cpp:48
    case K::RequestDemoEnd: // the window's gate, game_window_input.cpp:372
        return need(g.computerEscapeAction() == Game::EscapeAction::DemoEnd);
    case K::TakeOverComputer: return need(g.computerEscapeAction() == Game::EscapeAction::TakeOver);
    }
    return Rejection::BadArgument;
}

bool Authority::invoke(Game& g, const Command& c) {
    using K = CommandKind;
    switch (c.kind) {
    case K::Roll: return g.roll();
    case K::CancelRoll: return g.cancelRoll(c.a != 0);
    case K::Step: return g.step(Direction(c.a));
    case K::PressReturn: return g.pressReturn(c.a != 0);
    case K::EndTurn: return g.endTurn();
    case K::AnswerObstacle: return g.answerObstacle(c.a != 0);
    case K::DiscardForCard: return g.discardForCard(c.a);
    case K::PlayCard: return g.playCard(c.a, c.b);
    case K::OpenCardWindow: return g.openCardWindow();
    case K::Invest: return g.invest(c.a);
    case K::DeclineInvestment: g.declineInvestment(); return true;
    case K::BuyProperty: return g.buyProperty(c.a);
    case K::SellProperty: return g.sellProperty(c.a);
    case K::ForcedSell: return g.forcedSell(c.a, c.b);
    case K::BuyCard: return g.buyCard(c.a);
    case K::SellCard: return g.sellCard(c.a);
    case K::SwitchDriver: return g.switchDriver(c.a);
    case K::RisikoPress: return g.risikoPress();
    case K::RisikoStop: return g.risikoStop();
    case K::CloseStatement: return g.statementFinish();
    case K::RequestDemoEnd: return g.requestDemoEnd();
    case K::TakeOverComputer: return g.takeOverComputer();
    }
    return false;
}

void Authority::afterAccepted(const Command& c) {
    if (c.kind == CommandKind::SwitchDriver) // seg2:5EB4-5EDD toggled the slot's status byte
        controls_[size_t(c.a)] = game_.isComputer(c.a) ? SlotControl{Controller::Computer, kHostClient} : humanOf(c.client);
    else if (c.kind == CommandKind::TakeOverComputer) // seg1:0261-026E: status 1
        controls_[size_t(c.slot)] = humanOf(c.client);
}

void Authority::remember(ClientLog& log, uint64_t id, const CommandResult& result) {
    log.highest = id;
    log.recent.emplace_back(id, result);
    while (log.recent.size() > kRememberedIds) log.recent.pop_front();
}

CommandResult Authority::submit(const Command& sent) {
    Command command = sent;
    CommandResult r;
    r.revision = revision_;
    if (command.session != session_) { // another game's command: not remembered
        r.reason = Rejection::WrongSession;
        return r;
    }
    ClientLog& log = clients_[command.client];
    if (command.id <= log.highest) {
        for (const auto& [id, answer] : log.recent)
            if (id == command.id) {
                CommandResult again = answer;
                again.duplicate = true;
                return again;
            }
        r.reason = Rejection::OldId; // out of order or forgotten: never applied now
        return r;
    }
    const bool anyRevision = command.expectedRevision == kAnyRevision
                             && (command.kind == CommandKind::Step || command.kind == CommandKind::RisikoPress
                                 || command.kind == CommandKind::RisikoStop);
    Rejection why = command.expectedRevision != revision_ && !anyRevision ? Rejection::StaleRevision
                                                                          : senderCheck(command);
    // Round mp-net-hotseat: the owner's window decides what depends on its presentation
    // timing (the reels drawn at his cancel, his vehicle aligned at his Return), so his
    // command keeps his value (0 or 1); before, the host's own view replaced it (A3b) and a
    // host whose drawn vehicle had not stopped refused his arrival for ever.
    if (why == Rejection::None && command.client != kHostClient
        && (command.kind == CommandKind::CancelRoll || command.kind == CommandKind::PressReturn))
        command.a = command.a ? 1 : 0;
    if (why == Rejection::None) why = legality(game_, command);
    if (why == Rejection::None) {
        const bool quiet = command.kind == CommandKind::Step && game_.stepRefusedQuietly(Direction(command.a));
        const bool result = invoke(game_, command);
        if (!result && (quiet || unchangedWhenRefused(command.kind))) {
            why = Rejection::RefusedByRules;
        } else {
            r.accepted = true;
            r.ruleResult = result;
            r.revision = ++revision_;
            afterAccepted(command);
            record(LogEntry{LogEntry::Type::Command, command, ClockStep{}, RuleKind::MapCanvas, 0, revision_});
        }
    } else if (why == Rejection::WrongPhase && clearsLog(command.kind)) {
        game_.clearMessages();
    }
    r.reason = why;
    remember(log, command.id, r);
    return r;
}

} // namespace dtvr
