// SPDX-License-Identifier: GPL-3.0-only
// Tests of the host's clock (src/host_clock.hpp, stage A3b): local steps at once and as
// direct calls, a network step waiting for the remote view's PresentationDone or the
// timeout, the order of queued steps, any-revision commands and the host's own view of a
// remote CancelRoll / PressReturn.
#include "host_clock.hpp"
#include "save.hpp"

#include <array>
#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 7;

// A ring of 13 fields with towns on the even fields (as tests/authority_test.cpp).
Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? uint16_t(3) : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        t.entries[0].name = "Haus";
        t.entries[0].value = 20000;
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

uint64_t nextId = 1;
Command make(const Authority& au, CommandKind kind, int client, int a = 0) {
    Command c;
    c.session = kSession;
    c.id = nextId++;
    c.expectedRevision = au.revision();
    c.client = client;
    c.slot = Authority::actingSlot(au.game());
    c.kind = kind;
    c.a = a;
    return c;
}

const std::array<uint8_t, kPlayerSlots> kTwoHumans{1, 1, 0, 0, 0, 0, 0, 0};

// Plays the two humans (both of client 2) through the Authority until the current one is in a
// forced sale (seg1:4E39): every stop buys what it can, the stop ends by AutoEndTurn.
bool reachForcedSale(Authority& au) {
    const Game& g = au.game();
    for (int i = 0; i < 20000 && g.phase() != Game::Phase::GameOver; ++i) {
        if (g.forcedSale()) return true;
        if (g.phase() == Game::Phase::Statement) au.submit(make(au, CommandKind::CloseStatement, 2));
        else if (g.phase() == Game::Phase::Risiko) au.submit(make(au, CommandKind::RisikoStop, 2));
        else if (g.spinPending()) au.clock(ClockKind::FinishSpin);
        else if (g.lastFieldPending()) au.clock(ClockKind::SettleLastField);
        else if (g.obstacleQuestion().card >= 0) au.submit(make(au, CommandKind::AnswerObstacle, 2, 0));
        else if (g.investmentOffer() != EventKind::None) au.submit(make(au, CommandKind::DeclineInvestment, 2));
        else if (g.yellowCardPending()) au.submit(make(au, CommandKind::DiscardForCard, 2, 0));
        else if (g.phase() == Game::Phase::Roll) au.submit(make(au, CommandKind::Roll, 2));
        else if (g.phase() == Game::Phase::Move) {
            if (!au.submit(make(au, CommandKind::Step, 2, int(Direction::Right))).accepted)
                au.submit(make(au, CommandKind::PressReturn, 2, 1));
        } else if (g.phase() == Game::Phase::Arrived) {
            bool bought = false;
            for (int e = 0; e < 4 && !bought; ++e) bought = au.submit(make(au, CommandKind::BuyProperty, 2, e)).ruleResult;
            if (!bought) au.clock(ClockKind::AutoEndTurn);
        } else {
            au.clock(ClockKind::ComputerAdvance);
        }
    }
    return false;
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);

    // Local policy: every step at once, the same calls as directly (a computer game).
    {
        const std::array<uint8_t, kPlayerSlots> slots{2, 2, 2, 0, 0, 0, 0, 0};
        Game g(board, towns, slots, 20, 9), d(board, towns, slots, 20, 9);
        Authority au(g, kSession);
        HostClock clock(au, AckPolicy::Local);
        for (int i = 0; i < 3000 && g.phase() != Game::Phase::GameOver; ++i) {
            const HostClock::Proposal p = clock.propose(ClockKind::ComputerAdvance);
            CHECK(p.made && clock.pending().empty());
            CHECK(p.event.result == d.computerAdvance());
            if (!p.event.result && !g.computerTurnRunning()) {
                CHECK(clock.propose(ClockKind::RunComputerTurn).event.result == d.runComputerTurn());
            }
            g.takeNotices();
            d.takeNotices();
            if (i % 50 == 0) CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
        }
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
    }
    // Network policy: the remote player's slot window. FinishSpin waits for his
    // PresentationDone; a later host step queues behind it; the order is kept.
    {
        Game g(board, towns, kTwoHumans, 20, 3), d(board, towns, kTwoHumans, 20, 3);
        for (Game* x : {&g, &d}) x->setSpinPresentation(true);
        Authority au(g, kSession);
        HostClock clock(au, AckPolicy::Network);
        const int me = g.currentPlayer();
        CHECK(au.assignRemote(me, 3));
        CHECK(au.submit(make(au, CommandKind::Roll, 3)).accepted && d.roll());
        CHECK(g.spinPending() && HostClock::waitsFor(au, ClockKind::FinishSpin) == 3);
        const uint64_t revision = au.revision();
        const HostClock::Proposal p = clock.propose(ClockKind::FinishSpin);
        CHECK(!p.made && p.pending != 0 && g.spinPending() && au.revision() == revision);
        CHECK(clock.propose(ClockKind::FinishSpin).pending == p.pending && clock.pending().size() == 1);
        const HostClock::Proposal behind = clock.propose(ClockKind::TimeLimitSecond); // the host's own step
        CHECK(!behind.made && clock.pending().size() == 2);
        CHECK(!clock.presentationDone(PresentationDone{p.pending, kHostClient})); // not the waiting client
        CHECK(!clock.presentationDone(PresentationDone{999, 3}));
        std::vector<ClockEvent> made;
        CHECK(clock.presentationDone(PresentationDone{p.pending, 3}, &made));
        CHECK(made.size() == 2 && made[0].result == 1 && clock.pending().empty() && !g.spinPending());
        d.finishSpin();
        d.timeLimitSecond();
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
        // The same with the host's own player: at once.
        CHECK(au.assignLocal(me) && HostClock::waitsFor(au, ClockKind::FinishSpin) == kHostClient);
    }
    // Network policy: no timeout (user goal 2026-12-02): the remote player's vehicle on its
    // last field waits for his window however long; release() answers for a lost client.
    {
        Game g(board, towns, kTwoHumans, 20, 3);
        g.setSpinPresentation(true);
        g.setArrivalConfirm(true);
        Authority au(g, kSession);
        HostClock clock(au, AckPolicy::Network);
        CHECK(au.assignRemote(g.currentPlayer(), 4));
        CHECK(au.submit(make(au, CommandKind::Roll, 4)).accepted);
        CHECK(au.clock(ClockKind::FinishSpin).result == 1);
        for (int i = 0; i < 40 && !g.lastFieldPending(); ++i) {
            Command step = make(au, CommandKind::Step, 4, int(Direction::Right));
            step.expectedRevision = kAnyRevision;
            au.submit(step);
        }
        CHECK(g.lastFieldPending());
        CHECK(!clock.propose(ClockKind::SettleLastField).made);
        CHECK(clock.advance(60000).empty() && g.lastFieldPending());
        clock.release(4);
        const std::vector<ClockEvent> made = clock.advance(1);
        CHECK(made.size() == 1 && !g.lastFieldPending() && clock.now() == 60001);
        // Local policy never waits, also for a remote slot.
        Game h(board, towns, kTwoHumans, 20, 3);
        h.setSpinPresentation(true);
        Authority hu(h, kSession);
        HostClock local(hu, AckPolicy::Local);
        CHECK(hu.assignRemote(h.currentPlayer(), 4));
        CHECK(hu.submit(make(hu, CommandKind::Roll, 4)).accepted);
        CHECK(local.propose(ClockKind::FinishSpin).made && !h.spinPending());
    }
    // Recomp (round mp-net-turn2): the acting human's slot window waits without a timeout;
    // when his client is gone or his slot is played here, release() answers it.
    {
        Game g(board, towns, kTwoHumans, 20, 3);
        g.setSpinPresentation(true);
        Authority au(g, kSession);
        HostClock clock(au, AckPolicy::Network);
        CHECK(au.assignRemote(g.currentPlayer(), 4));
        CHECK(au.submit(make(au, CommandKind::Roll, 4)).accepted);
        CHECK(!clock.propose(ClockKind::FinishSpin).made);
        CHECK(clock.advance(5000).empty() && g.spinPending() && clock.pending().size() == 1);
        // User decision 2026-12-02: Risiko's ticks follow his window (the press counts on his screen).
        CHECK(HostClock::waitsFor(au, ClockKind::RisikoTick) == 4);
        clock.release(3); // another client: nothing
        CHECK(clock.advance(0).empty() && g.spinPending());
        clock.release(4);
        const std::vector<ClockEvent> made = clock.advance(0);
        CHECK(made.size() == 1 && !g.spinPending() && clock.pending().empty());
    }
    // Recomp: a queued step whose state the game has left is dropped unmade, and the steps
    // behind it go on at once (the remote roll taken back while its FinishSpin waited).
    {
        Game g(board, towns, kTwoHumans, 20, 3), d(board, towns, kTwoHumans, 20, 3);
        for (Game* x : {&g, &d}) x->setSpinPresentation(true);
        Authority au(g, kSession);
        au.setHostView([] { return false; }, [] { return false; });
        HostClock clock(au, AckPolicy::Network);
        CHECK(au.assignRemote(g.currentPlayer(), 2));
        CHECK(au.submit(make(au, CommandKind::Roll, 2)).accepted && d.roll());
        CHECK(!clock.propose(ClockKind::FinishSpin).made);
        CHECK(!clock.propose(ClockKind::TimeLimitSecond).made && clock.pending().size() == 2);
        CHECK(au.submit(make(au, CommandKind::CancelRoll, 2, 0)).accepted && !g.spinPending());
        CHECK(d.cancelRoll(false));
        const uint64_t revision = au.revision();
        const std::vector<ClockEvent> made = clock.advance(0);
        CHECK(made.size() == 1 && clock.pending().empty()); // only the host's own step
        d.timeLimitSecond();
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d) && au.revision() >= revision);
        ClockStep settle{ClockKind::SettleLastField, CommandKind::Roll, 0, -1};
        CHECK(!HostClock::applies(g, settle) && HostClock::applies(g, ClockStep{ClockKind::TimeLimitSecond, CommandKind::Roll, 0, -1}));
        CHECK(!HostClock::applies(g, ClockStep{ClockKind::AutoEndTurn, CommandKind::Roll, 0, -1}));
    }
    // Any revision: a held arrow and the Risiko keys only.
    {
        Game g(board, towns, kTwoHumans, 20, 3);
        Authority au(g, kSession);
        Command roll = make(au, CommandKind::Roll, kHostClient);
        roll.expectedRevision = kAnyRevision;
        CHECK(au.submit(roll).reason == Rejection::StaleRevision);
        CHECK(au.submit(make(au, CommandKind::Roll, kHostClient)).accepted);
        for (int i = 0; i < 2; ++i) { // two steps sent before any answer
            Command step = make(au, CommandKind::Step, kHostClient, int(Direction::Right));
            step.expectedRevision = kAnyRevision;
            const CommandResult r = au.submit(step);
            CHECK(r.reason != Rejection::StaleRevision);
        }
    }
    // Round mp-net-hotseat: a remote CancelRoll / PressReturn keeps the owner's value (his
    // window's presentation timing), whatever the host's own view says.
    {
        Game g(board, towns, kTwoHumans, 20, 3), d(board, towns, kTwoHumans, 20, 3);
        for (Game* x : {&g, &d}) x->setSpinPresentation(true);
        Authority au(g, kSession);
        au.setHostView([] { return false; }, [] { return false; }); // the host: nothing drawn, not aligned
        CHECK(au.assignRemote(g.currentPlayer(), 2));
        CHECK(au.submit(make(au, CommandKind::Roll, 2)).accepted && d.roll());
        Command cancel = make(au, CommandKind::CancelRoll, 2, 5); // the owner: drawn (any non-zero)
        CHECK(au.submit(cancel).accepted && !g.spinPending());
        CHECK(d.cancelRoll(true));
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
        CHECK(au.submit(make(au, CommandKind::Roll, 2)).accepted && d.roll());
        CHECK(au.clock(ClockKind::FinishSpin).result == 1);
        d.finishSpin();
        const CommandResult r = au.submit(make(au, CommandKind::PressReturn, 2, 1)); // the owner: aligned
        CHECK(r.accepted);
        d.pressReturn(true);
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
    }

    // Round mp-net-parity10: a human's forced sale ends only through its window's EndTurn
    // (seg2:1618 -> seg1:4E39, modal seg6:0FB4 until seg1:5748; nextPlayer seg2:161D after
    // it). A queued AutoEndTurn is dropped while it stands; the refused EndTurn leaves the
    // turn to the reopened window.
    {
        bool found = false;
        for (uint16_t seed = 1; seed <= 60 && !found; ++seed) {
            Game g(board, towns, kTwoHumans, 20, seed);
            Authority au(g, kSession);
            CHECK(au.assignRemote(0, 2) && au.assignRemote(1, 2));
            if (!reachForcedSale(au)) continue;
            found = true;
            const int turn = g.turnSerial();
            const ClockStep end{ClockKind::AutoEndTurn, CommandKind::Roll, 0, -1};
            CHECK(g.phase() == Game::Phase::Arrived && !HostClock::applies(g, end));
            HostClock clock(au, AckPolicy::Network);
            const HostClock::Proposal p = clock.propose(end);
            CHECK(!p.made && p.pending != 0);
            std::vector<ClockEvent> made;
            CHECK(clock.presentationDone(PresentationDone{p.pending, 2}, &made));
            CHECK(made.empty() && clock.pending().empty() && g.forcedSale() && g.turnSerial() == turn);
            Command stale = make(au, CommandKind::EndTurn, 2);
            stale.expectedRevision = au.revision() + 1;
            CHECK(au.submit(stale).reason == Rejection::StaleRevision && g.forcedSale() && g.turnSerial() == turn);
            if (!g.forcedSaleLocked()) {
                CHECK(au.submit(make(au, CommandKind::EndTurn, 2)).ruleResult);
                CHECK(!g.forcedSale() && g.turnSerial() != turn);
            }
        }
        CHECK(found);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
