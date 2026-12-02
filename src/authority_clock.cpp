// SPDX-License-Identifier: GPL-3.0-only
// The host's clock steps and the session rules of the authority (stage A3a,
// docs/architecture.md "Stand A3a").
#include "authority.hpp"

namespace dtvr {

namespace {

int clockCall(Game& g, const ClockStep& s) {
    switch (s.kind) {
    case ClockKind::FinishSpin: return g.finishSpin();
    case ClockKind::SettleLastField: g.settleLastField(); return 1;
    case ClockKind::FlightReturn: return g.pressReturn(true);
    case ClockKind::AutoEndTurn: return g.endTurn();
    case ClockKind::TimeLimitSecond: return g.timeLimitSecond();
    case ClockKind::RisikoTick: return g.risikoTick();
    case ClockKind::ComputerAdvance: return g.computerAdvance();
    case ClockKind::RunComputerTurn: return g.runComputerTurn();
    case ClockKind::PressComputerCard: return g.pressComputerCard();
    case ClockKind::DropComputerCard: g.dropComputerCard(); return 1;
    case ClockKind::PressComputerTown: return g.pressComputerTownAction();
    case ClockKind::SkipComputerTown: g.skipComputerTownAction(); return 1;
    case ClockKind::CloseComputerTown: g.closeComputerTown(); return 1;
    case ClockKind::PressComputerShop: return g.pressComputerShopAction();
    case ClockKind::SkipComputerShop: g.skipComputerShopAction(); return 1;
    case ClockKind::CloseComputerShop: g.closeComputerShop(); return 1;
    case ClockKind::PressComputerSale: return g.pressComputerSaleAction();
    case ClockKind::SkipComputerSale: g.skipComputerSaleAction(); return 1;
    case ClockKind::CloseComputerSale: g.closeComputerSale(); return 1;
    case ClockKind::BalanceAnnounce: return g.balanceAnnounce();
    case ClockKind::BalanceSpeak: return g.balanceSpeak();
    case ClockKind::BalanceClose: return g.balanceClose();
    case ClockKind::BalanceFinish: return g.balanceFinish();
    case ClockKind::ComputerCall: {
        Command c;
        c.kind = s.call;
        c.a = s.a;
        c.b = s.b;
        return Authority::invoke(g, c);
    }
    }
    return 0;
}

// The clock step would change nothing (stage A3b, revision only on a change). Checked on
// the Game's guards that come before any write: computerAdvance's waits
// (Game::computerAdvanceIdle), finishSpin without a pending spin (game.cpp finishSpin),
// timeLimitSecond without a running timer (seg2:3B22, game_cards.cpp) and risikoTick outside
// the Risiko phase (game_risiko.cpp); only the viewer log may be cleared then. Every other
// step is called only when it is due and counts as a change.
bool idle(const Game& g, ClockKind kind) {
    switch (kind) {
    case ClockKind::ComputerAdvance: return g.computerAdvanceIdle();
    case ClockKind::FinishSpin: return !g.spinPending();
    case ClockKind::TimeLimitSecond:
        return !g.timeLimitRunning() || g.currentPlayer() < 0 || g.phase() == Game::Phase::GameOver;
    case ClockKind::RisikoTick: return g.phase() != Game::Phase::Risiko;
    default: return false;
    }
}

} // namespace

ClockEvent Authority::clock(const ClockStep& step) {
    ClockEvent e;
    const bool unchanged = idle(game_, step.kind);
    e.result = clockCall(game_, step);
    e.id = ++clockEvents_;
    e.revision = unchanged ? revision_ : ++revision_;
    e.changed = !unchanged;
    if (e.changed) record(LogEntry{LogEntry::Type::Clock, Command{}, step, RuleKind::MapCanvas, 0, revision_});
    return e;
}

int Authority::invokeClock(Game& game, const ClockStep& step) { return clockCall(game, step); }

void Authority::readRules() {
    rules_.mapCanvas = game_.mapCanvas();
    rules_.timeLimit = game_.timeLimit();
    rules_.computerExtraCards = game_.computerExtraCards();
    rules_.randomEvents = game_.randomEvents();
    rules_.colorcycle = game_.colorcycle();
}

bool Authority::applyRule(Game& g, RuleKind kind, int value) {
    switch (kind) {
    case RuleKind::MapCanvas: return g.setMapCanvas(value);
    case RuleKind::TimeLimit: g.setTimeLimit(value != 0); return true;
    case RuleKind::ComputerExtraCards: g.setComputerExtraCards(value != 0); return true;
    case RuleKind::RandomEvents: g.setRandomEvents(value != 0); return true;
    case RuleKind::Colorcycle: g.setColorcycle(value != 0); return true; // also seg5:186A(DS:A100, 0)
    }
    return false;
}

bool Authority::setRule(RuleKind kind, int value) {
    if (network_) return false; // a network game keeps the rules of its start (recomp)
    int old = 0;
    switch (kind) {
    case RuleKind::MapCanvas: old = rules_.mapCanvas; break;
    case RuleKind::TimeLimit: old = rules_.timeLimit; break;
    case RuleKind::ComputerExtraCards: old = rules_.computerExtraCards; break;
    case RuleKind::RandomEvents: old = rules_.randomEvents; break;
    case RuleKind::Colorcycle: old = rules_.colorcycle; break;
    }
    if (!applyRule(game_, kind, value)) return false;
    readRules();
    // Colorcycle is an event even unchanged: seg5:186A runs again at OPTION's close.
    if (old != value || kind == RuleKind::Colorcycle) {
        ++revision_;
        record(LogEntry{LogEntry::Type::Rule, Command{}, ClockStep{}, kind, value, revision_});
    }
    return true;
}

} // namespace dtvr
