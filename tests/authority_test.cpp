// SPDX-License-Identifier: GPL-3.0-only
// Tests of the command boundary (src/command.hpp, src/authority.hpp; stage A1): scripted
// games through the Authority against the same calls made directly on a second Game, with
// the save codec compared after every step, and per command kind a valid command, a wrong
// sender, a wrong phase, a duplicate and a stale revision.
#include "authority.hpp"
#include "cards.hpp"
#include "local_input.hpp"
#include "save.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 0x5EED;

// A ring of 13 fields: towns (kind 4) with four properties on the even fields, London and
// Rom (kind 6) at 0 and 12; the odd fields are yellow (3), money (1 / 2) and card shops (5).
Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    towns.clear();
    static constexpr uint16_t odd[6] = {3, 1, 5, 2, 3, 5};
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? odd[size_t(i / 2)] : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 15000 * e + 1000 * i);
            t.entries[size_t(e)].words = {uint16_t(4 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

// The window's call for a command, written out independently of Authority::apply.
bool direct(Game& g, const Command& c) {
    switch (c.kind) {
    case CommandKind::Roll: return g.roll();
    case CommandKind::CancelRoll: return g.cancelRoll(c.a != 0);
    case CommandKind::Step: return g.step(Direction(c.a));
    case CommandKind::PressReturn: return g.pressReturn(c.a != 0);
    case CommandKind::EndTurn: return g.endTurn();
    case CommandKind::AnswerObstacle: return g.answerObstacle(c.a != 0);
    case CommandKind::DiscardForCard: return g.discardForCard(c.a);
    case CommandKind::PlayCard: return g.playCard(c.a, c.b);
    case CommandKind::OpenCardWindow: return g.openCardWindow();
    case CommandKind::Invest: return g.invest(c.a);
    case CommandKind::DeclineInvestment: g.declineInvestment(); return true;
    case CommandKind::BuyProperty: return g.buyProperty(c.a);
    case CommandKind::SellProperty: return g.sellProperty(c.a);
    case CommandKind::ForcedSell: return g.forcedSell(c.a, c.b);
    case CommandKind::BuyCard: return g.buyCard(c.a);
    case CommandKind::SellCard: return g.sellCard(c.a);
    case CommandKind::SwitchDriver: return g.switchDriver(c.a);
    case CommandKind::RisikoPress: return g.risikoPress();
    case CommandKind::RisikoStop: return g.risikoStop();
    case CommandKind::CloseStatement: return g.statementFinish();
    case CommandKind::RequestDemoEnd: return g.requestDemoEnd();
    case CommandKind::TakeOverComputer: return g.takeOverComputer();
    }
    return false;
}

bool escapeKind(CommandKind k) { return k == CommandKind::TakeOverComputer || k == CommandKind::RequestDemoEnd; }

uint64_t nextId = 1;
std::array<int, kCommandKinds> kindCount{};
Command make(const Authority& au, CommandKind kind, int a = 1, int b = 1) {
    Command c;
    c.session = kSession;
    c.id = nextId++;
    c.expectedRevision = au.revision();
    c.slot = Authority::actingSlot(au.game());
    c.client = au.control(c.slot).client;
    c.kind = kind;
    c.a = a;
    c.b = b;
    return c;
}

void drain(Game& g) { g.takeNotices(); g.takeSounds(); g.takeFilms(); g.takeMusic(); }

// One step of the clock (stage A3), the same direct call on both games.
void clockStep(Game& g) {
    if (g.phase() == Game::Phase::Statement) g.statementFinish();
    else if (g.phase() == Game::Phase::Risiko) g.risikoTick();
    else if (g.spinPending()) g.finishSpin();
    else if (g.computerControls() || g.computerTurnRunning()) {
        if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
    }
}

// The same step through the host's clock (stage A3a): one event and one revision each.
void clockStepHost(Authority& au) {
    const Game& g = au.game();
    const uint64_t before = au.revision(), events = au.clockEvents();
    int made = 0, changed = 0;
    auto step = [&](const ClockStep& s) {
        const ClockEvent e = au.clock(s);
        ++made;
        changed += e.changed;
        return e;
    };
    auto kind = [](ClockKind k) { return ClockStep{k, CommandKind::Roll, 0, -1}; };
    if (g.phase() == Game::Phase::Statement) step(ClockStep{ClockKind::ComputerCall, CommandKind::CloseStatement, 0, -1});
    else if (g.phase() == Game::Phase::Risiko) step(kind(ClockKind::RisikoTick));
    else if (g.spinPending()) step(kind(ClockKind::FinishSpin));
    else if (g.computerControls() || g.computerTurnRunning()) {
        const bool idle = g.computerAdvanceIdle();
        const std::string state = SaveCodec::encode(g);
        const ClockEvent e = step(kind(ClockKind::ComputerAdvance));
        CHECK(e.changed == !idle);
        if (idle) CHECK(SaveCodec::encode(g) == state && !e.result); // a waiting call changes nothing
        if (!e.result && !g.computerTurnRunning()) step(kind(ClockKind::RunComputerTurn));
    }
    // A clock event raises the revision only when it changed the game (stage A3b).
    CHECK(au.revision() == before + uint64_t(changed) && au.clockEvents() == events + uint64_t(made));
}

// The first accepted command of each kind with the state before it, and a state where
// each kind is refused for its phase.
struct Samples {
    std::array<std::unique_ptr<Game>, kCommandKinds> valid, wrongPhase;
    std::array<Command, kCommandKinds> command{};
    std::unique_ptr<Game> question; // a human's obstacle question (seg2:24A6) is open
};

// `hoard`: no voluntary cards and every shop visit buys, so that hands fill (seg3:1057).
Command sensible(const Game& g, const Authority& au, std::minstd_rand& r, bool hoard) {
    using K = CommandKind;
    auto pick = [&](int n) { return int(r() % uint32_t(n)); };
    if (g.phase() == Game::Phase::Statement) return make(au, K::CloseStatement);
    if (g.phase() == Game::Phase::Risiko) return make(au, pick(2) ? K::RisikoPress : K::RisikoStop);
    if (g.spinPending()) return make(au, K::CancelRoll, pick(2));
    if (g.obstacleQuestion().card >= 0) return make(au, K::AnswerObstacle, pick(2));
    if (g.investmentOffer() != EventKind::None)
        return pick(2) ? make(au, K::Invest, 1000 * (1 + pick(40))) : make(au, K::DeclineInvestment);
    if (g.yellowCardPending()) return make(au, K::DiscardForCard, pick(8));
    if (g.forcedSale()) return pick(3) ? make(au, K::ForcedSell, pick(7), pick(4)) : make(au, K::EndTurn);
    switch (g.phase()) {
    case Game::Phase::Roll: {
        const int me = g.currentPlayer();
        for (int slot = 0; slot < 8; ++slot) // Risiko (type 26, seg7:674D) whenever it is in the hand
            if (g.deck().typeOfSlot(g.hand(me)[size_t(slot)]) == 26 && pick(2)) return make(au, K::PlayCard, slot);
        const int x = pick(20);
        if (x < 3 && !hoard) return make(au, K::PlayCard, pick(8), pick(3) ? pick(8) : 1 + pick(4));
        if (x == 3) return make(au, K::OpenCardWindow);
        if (x == 4 && pick(4) == 0) return make(au, K::SwitchDriver, pick(3));
        return make(au, K::Roll);
    }
    case Game::Phase::Move:
        if (g.arrivalDue() || g.lastFieldPending()) return make(au, K::PressReturn, 1);
        return make(au, K::Step, pick(5) ? (pick(3) ? 2 : 4) : 1 + pick(4));
    case Game::Phase::Arrived: {
        if (g.atCardField() && (hoard || pick(3) == 0)) {
            const auto offers = g.cardOffers();
            if (!offers.empty() && (hoard || pick(2)))
                return make(au, K::BuyCard, offers[size_t(pick(int(offers.size())))].type);
            return make(au, K::SellCard, pick(8));
        }
        const int town = g.townAt(g.playerField(g.currentPlayer()));
        if (town >= 0)
            for (int e = 0; e < 4; ++e) // an own entry here is sold now and then
                if (g.economy().town(town).entries[size_t(e)].owner == uint8_t(g.currentPlayer()) && pick(3) == 0)
                    return make(au, K::SellProperty, e);
        if (pick(4) == 0) return make(au, pick(4) ? K::BuyProperty : K::SellProperty, pick(4));
        if (pick(6) == 0) return make(au, K::PlayCard, pick(8), pick(8));
        return make(au, K::EndTurn);
    }
    default: return make(au, K::EndTurn);
    }
}

Command anyCommand(const Authority& au, std::minstd_rand& r) {
    auto pick = [&](int n) { return int(r() % uint32_t(n)); };
    // Arguments mostly in range; out of range ones are refused before Game sees them.
    return make(au, CommandKind(pick(kCommandKinds)), pick(12) - 1, pick(12) - 1);
}

// Plays one scripted game through the Authority and directly; true at the game's end.
void scriptedGame(const Board& board, const std::vector<Town>& towns, const std::array<uint8_t, kPlayerSlots>& slots,
                  uint16_t seed, bool demo, Samples& samples, int& commands, int& accepted) {
    Game ga(board, towns, slots, 50, seed), gd(board, towns, slots, 50, seed);
    for (Game* g : {&ga, &gd}) {
        g->setSpinPresentation(true);
        g->setArrivalConfirm(true);
        g->setStatementWindow(true);
        g->setDemo(demo);
    }
    Authority au(ga, kSession);
    std::minstd_rand r(seed * 7919u + 1u);
    for (int i = 0; i < 2500 && ga.phase() != Game::Phase::GameOver; ++i) {
        if (i % 97 == 50 && ga.phase() == Game::Phase::Roll && !ga.spinPending()) { // developer --event on both
            ga.triggerEvent(EventKind::Professor);
            gd.triggerEvent(EventKind::Professor);
        }
        const int acting = Authority::actingSlot(ga);
        const bool computer = ga.isComputer(acting);
        if (!samples.question && !computer && ga.obstacleQuestion().card >= 0) samples.question.reset(new Game(ga));
        // States for the wrong-phase checks: the sender is right, the phase is not.
        for (int k = 0; k < kCommandKinds; ++k) {
            if (samples.wrongPhase[size_t(k)] || escapeKind(CommandKind(k)) != computer) continue;
            Command c = make(au, CommandKind(k));
            if (Authority::legality(ga, c) == Rejection::WrongPhase && au.control(acting).client == kHostClient
                && (computer ? au.control(acting).controller == Controller::Computer : !ga.isComputer(acting)))
                samples.wrongPhase[size_t(k)].reset(new Game(ga));
        }
        Command c;
        bool command = true;
        if (computer) {
            command = r() % 12 == 0;
            if (command) c = make(au, r() % 2 ? CommandKind::TakeOverComputer : CommandKind::RequestDemoEnd);
        } else if ((ga.spinPending() || ga.phase() == Game::Phase::Risiko) && r() % 3) {
            command = false;
        } else {
            c = r() % 5 ? sensible(ga, au, r, seed % 2 == 0) : anyCommand(au, r);
        }
        if (!command) {
            clockStepHost(au);
            clockStep(gd);
        } else {
            ++commands;
            const std::string before = SaveCodec::encode(ga);
            std::unique_ptr<Game> copy(new Game(ga));
            const uint64_t revision = au.revision();
            const CommandResult res = au.submit(c);
            CHECK(!res.duplicate && res.reason != Rejection::StaleRevision);
            if (res.accepted) {
                ++accepted;
                ++kindCount[size_t(c.kind)];
                CHECK(res.revision == revision + 1 && au.revision() == revision + 1);
                CHECK(direct(gd, c) == res.ruleResult);
                if (!samples.valid[size_t(c.kind)]) {
                    samples.valid[size_t(c.kind)] = std::move(copy);
                    samples.command[size_t(c.kind)] = c;
                }
            } else {
                CHECK(au.revision() == revision && SaveCodec::encode(ga) == before);
                // The window would have made the call where the Game refuses by itself;
                // it would not have sent the others (seg1:00D2, the menus' gates).
                const bool windowCalls = res.reason == Rejection::RefusedByRules
                    || (res.reason == Rejection::WrongPhase && c.kind != CommandKind::OpenCardWindow
                        && c.kind != CommandKind::RequestDemoEnd);
                // Declining without an offer is a no-op of a void method (game_cards.cpp:398).
                if (windowCalls && direct(gd, c) && c.kind != CommandKind::DeclineInvestment) {
                    std::fprintf(stderr, "%s refused (%s) but the direct call applied (phase %d)\n",
                                 commandKindName(c.kind), rejectionName(res.reason), int(gd.phase()));
                    ++failures;
                }
            }
        }
        CHECK(ga.messages() == gd.messages()); // the viewer log (--play, the window's report)
        drain(ga);
        drain(gd);
        const std::string a = SaveCodec::encode(ga), d = SaveCodec::encode(gd);
        CHECK(a == d);
        if (a != d) {
            std::fprintf(stderr, "seed %u step %d: %s diverged\n", unsigned(seed), i,
                         command ? commandKindName(c.kind) : "clock");
            return;
        }
    }
}

void checkKind(int k, const Samples& s) {
    const CommandKind kind = CommandKind(k);
    const char* name = commandKindName(kind);
    if (!s.valid[size_t(k)]) { std::fprintf(stderr, "no accepted %s\n", name); ++failures; return; }
    const Command recorded = s.command[size_t(k)];
    // Valid: accepted, revision 1, the same state as the direct call.
    Game g(*s.valid[size_t(k)]), d(*s.valid[size_t(k)]);
    Authority au(g, kSession);
    Command c = make(au, kind, recorded.a, recorded.b);
    const CommandResult ok = au.submit(c);
    CHECK(ok.accepted && ok.reason == Rejection::None && ok.revision == 1 && au.revision() == 1);
    CHECK(direct(d, c) == ok.ruleResult);
    CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
    // Duplicate: the first answer again, nothing applied twice.
    const std::string after = SaveCodec::encode(g);
    const CommandResult again = au.submit(c);
    CHECK(again.duplicate && again.accepted && again.revision == 1 && au.revision() == 1);
    CHECK(SaveCodec::encode(g) == after);
    // Stale revision: a new id that still expects revision 0.
    Command stale = c;
    stale.id = nextId++;
    const CommandResult old = au.submit(stale);
    CHECK(!old.accepted && old.reason == Rejection::StaleRevision && old.revision == 1);
    CHECK(SaveCodec::encode(g) == after);
    // Wrong sender: another client for the acting slot, another slot, an unknown slot.
    {
        Game w(*s.valid[size_t(k)]);
        const std::string start = SaveCodec::encode(w);
        Authority wa(w, kSession);
        Command other = make(wa, kind, recorded.a, recorded.b);
        other.client = 3;
        const bool hostOnly = kind == CommandKind::SwitchDriver || escapeKind(kind); // user decision 2026-12-01
        CHECK(wa.submit(other).reason == (hostOnly ? Rejection::HostOnly : Rejection::NotOwner));
        Command slot = make(wa, kind, recorded.a, recorded.b);
        slot.slot = (slot.slot + 1) % kPlayerSlots;
        CHECK(wa.submit(slot).reason == Rejection::NotYourTurn);
        Command none = make(wa, kind, recorded.a, recorded.b);
        none.slot = 9;
        CHECK(wa.submit(none).reason == Rejection::BadSlot);
        Command session = make(wa, kind, recorded.a, recorded.b);
        session.session = kSession + 1;
        CHECK(wa.submit(session).reason == Rejection::WrongSession);
        CHECK(wa.revision() == 0 && SaveCodec::encode(w) == start);
    }
    // Wrong phase.
    if (!s.wrongPhase[size_t(k)]) { std::fprintf(stderr, "no wrong phase for %s\n", name); ++failures; return; }
    Game p(*s.wrongPhase[size_t(k)]);
    const std::string start = SaveCodec::encode(p);
    Authority pa(p, kSession);
    const CommandResult wrong = pa.submit(make(pa, kind));
    CHECK(!wrong.accepted && wrong.reason == Rejection::WrongPhase && pa.revision() == 0);
    CHECK(SaveCodec::encode(p) == start);
}


// A save line `name ...` with its field `index` (after the name) replaced.
std::string withField(const std::string& save, const std::string& name, int index, const std::string& value) {
    std::istringstream in(save);
    std::string out, line;
    while (std::getline(in, line)) {
        if (line.rfind(name + ' ', 0) == 0) {
            std::istringstream words(line);
            std::vector<std::string> w;
            for (std::string x; words >> x;) w.push_back(x);
            w[size_t(index) + 1] = value;
            line.clear();
            for (size_t i = 0; i < w.size(); ++i) line += (i ? " " : "") + w[i];
        }
        out += line + '\n';
    }
    return out;
}

// A command that changes the game while its method returns false: accepted with the result
// false, revision + 1, the same state as the direct call, and not the state before.
void checkChangeWithFalse(const Game& state, CommandKind kind, int a, int b) {
    Game g(state), d(state);
    const std::string before = SaveCodec::encode(g);
    Authority au(g, kSession);
    const Command c = make(au, kind, a, b);
    const CommandResult r = au.submit(c);
    CHECK(r.accepted && !r.ruleResult && r.revision == 1 && au.revision() == 1);
    CHECK(!direct(d, c));
    CHECK(SaveCodec::encode(g) == SaveCodec::encode(d) && SaveCodec::encode(g) != before);
    CHECK(g.messages() == d.messages());
    if (!r.accepted) std::fprintf(stderr, "%s: %s\n", commandKindName(kind), rejectionName(r.reason));
}

void checkFalsePaths(const Board& board, const std::vector<Town>& towns, const Samples& samples) {
    Game fresh(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 5);
    fresh.setSpinPresentation(true);
    fresh.setArrivalConfirm(true);
    const int me = fresh.currentPlayer();
    std::string error;
    // Return in the Roll phase with Verdoppeln active (DS:2EB0, seg2:0CE8): no arrival.
    {
        Game g(fresh);
        CHECK(SaveCodec::decode(g, withField(SaveCodec::encode(fresh), "state", 3, "1"), error));
        checkChangeWithFalse(g, CommandKind::PressReturn, 1, -1);
    }
    // Blocked cards (kFlagCardsBlocked, seg2:0B29): text 1020 + random(2), the window stays shut.
    {
        Game g(fresh);
        const std::string flags = std::to_string(fresh.players()[size_t(me)].flags | kFlagCardsBlocked);
        CHECK(SaveCodec::decode(g, withField(SaveCodec::encode(fresh), "player " + std::to_string(me), 2, flags), error));
        CHECK(g.players()[size_t(me)].flags & kFlagCardsBlocked);
        checkChangeWithFalse(g, CommandKind::OpenCardWindow, 1, -1);
        int slot = -1;
        for (int i = 0; i < 8 && slot < 0; ++i)
            if (g.hand(me)[size_t(i)] != Deck::kTaken) slot = i;
        CHECK(slot >= 0);
        if (slot >= 0) checkChangeWithFalse(g, CommandKind::PlayCard, slot, -1);
    }
    // The obstacle question answered No (seg2:24FF): the vehicle stops in front of it.
    CHECK(samples.question != nullptr);
    if (samples.question) {
        checkChangeWithFalse(*samples.question, CommandKind::AnswerObstacle, 0, -1);
        Game g(*samples.question), d(*samples.question);
        Authority au(g, kSession);
        const Command yes = make(au, CommandKind::AnswerObstacle, 1, -1);
        const CommandResult r = au.submit(yes);
        CHECK(r.accepted && r.ruleResult == direct(d, yes) && SaveCodec::encode(g) == SaveCodec::encode(d));
    }
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Samples samples;
    int commands = 0, accepted = 0;
    for (uint16_t seed = 1; seed <= 8; ++seed)
        scriptedGame(board, towns, {1, 1, 2, 0, 0, 0, 0, 0}, seed, false, samples, commands, accepted);
    for (uint16_t seed = 1; seed <= 3; ++seed) // a single human and his computer opponent
        scriptedGame(board, towns, {1, 0, 0, 0, 0, 0, 0, 0}, seed, false, samples, commands, accepted);
    for (uint16_t seed = 1; seed <= 3; ++seed) // the title's Demo (DS:14): Escape ends it
        scriptedGame(board, towns, {2, 2, 0, 0, 0, 0, 0, 0}, seed, true, samples, commands, accepted);
    std::printf("scripted: %d commands, %d accepted\n", commands, accepted);
    for (int k = 0; k < kCommandKinds; ++k) std::printf("  %s %d\n", commandKindName(CommandKind(k)), kindCount[size_t(k)]);
    CHECK(accepted > 500);
    for (int k = 0; k < kCommandKinds; ++k) checkKind(k, samples);

    checkFalsePaths(board, towns, samples);

    // Ids per client increase; the last Authority::kRememberedIds answers are repeated.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        Command first = make(au, CommandKind::Step, 1); // phase Roll: refused, but remembered
        first.id = 10;
        CHECK(au.submit(first).reason == Rejection::WrongPhase);
        Command lower = first;
        lower.id = 9;
        CHECK(au.submit(lower).reason == Rejection::OldId);
        CHECK(au.submit(first).duplicate);
        for (uint64_t id = 11; id < 11 + Authority::kRememberedIds; ++id) {
            Command c = first;
            c.id = id;
            au.submit(c);
        }
        const CommandResult forgotten = au.submit(first);
        CHECK(!forgotten.duplicate && forgotten.reason == Rejection::OldId);
        Command recent = first;
        recent.id = 11 + Authority::kRememberedIds - 1;
        CHECK(au.submit(recent).duplicate);
        Command other = first; // another client counts on its own
        other.client = 2;
        other.id = 1;
        CHECK(au.submit(other).reason == Rejection::NotOwner);
        CHECK(au.revision() == 0);
    }
    // A step without a road changes nothing: refused, no revision (Game::stepRefusedQuietly).
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        CHECK(au.submit(make(au, CommandKind::Roll)).accepted && g.phase() == Game::Phase::Move);
        const std::string before = SaveCodec::encode(g);
        const CommandResult up = au.submit(make(au, CommandKind::Step, int(Direction::Up))); // the ring has no road up
        CHECK(!up.accepted && up.reason == Rejection::RefusedByRules && au.revision() == 1);
        CHECK(SaveCodec::encode(g) == before);
        CHECK(au.submit(make(au, CommandKind::Step, int(Direction::Right))).accepted && au.revision() == 2);
    }
    // Upper bounds of the arguments.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        CHECK(au.submit(make(au, CommandKind::PlayCard, 0, 99)).reason == Rejection::BadArgument);
        CHECK(au.submit(make(au, CommandKind::PlayCard, 0, -2)).reason == Rejection::BadArgument);
        CHECK(au.submit(make(au, CommandKind::BuyCard, kCardTypes)).reason == Rejection::BadArgument);
        CHECK(au.submit(make(au, CommandKind::ForcedSell, int(towns.size()), 0)).reason == Rejection::BadArgument);
        CHECK(au.revision() == 0);
    }
    // Mitspieler is the host's decision: a remote client may not send it, the host may also
    // on a remote player's turn.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer(), other = (me + 1) % 2;
        CHECK(au.assignRemote(me, 5));
        Command remote = make(au, CommandKind::SwitchDriver, other);
        CHECK(remote.client == 5 && au.submit(remote).reason == Rejection::HostOnly);
        Command host = make(au, CommandKind::SwitchDriver, other);
        host.client = kHostClient;
        CHECK(au.submit(host).accepted && g.isComputer(other));
    }
    // LocalInput: a human's input is a command; the same call while the computer drives the
    // acting slot (the window's decline of a computer's offer, seg6:0FB4) is made directly.
    {
        const std::array<uint8_t, kPlayerSlots> slots{2, 1, 0, 0, 0, 0, 0, 0};
        Game g(board, towns, slots, 0, 1), d(board, towns, slots, 0, 1);
        for (Game* x : {&g, &d}) { x->setRandomEvents(false); x->triggerEvent(EventKind::Professor); x->setInvestmentWindow(true); }
        Authority au(g, kSession);
        LocalInput local(au);
        CHECK(g.isComputer(g.currentPlayer()) && g.investmentOffer() == EventKind::Professor);
        CHECK(local.act(CommandKind::DeclineInvestment) && au.revision() == 1 && au.clockEvents() == 1); // a clock event
        d.declineInvestment();
        CHECK(SaveCodec::encode(g) == SaveCodec::encode(d));
        CHECK(!local.act(CommandKind::Roll) && au.revision() == 2); // the computer's turn: refused by Game as before
        Game h(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority hu(h, kSession);
        LocalInput human(hu);
        CHECK(human.act(CommandKind::Roll) && hu.revision() == 1);
        CHECK(!human.act(CommandKind::Roll) && hu.revision() == 1 && h.messages().empty()); // refused, log cleared
        const CommandResult r = human.submit(CommandKind::Roll);
        CHECK(r.reason == Rejection::WrongPhase && r.revision == 1);
    }
    // Round mp-net-parity5: where a row or offer command is decided elsewhere (a network
    // client's own, sent to the host, or another owner's input replayed), act() answers with
    // its outcome on a copy of the game (seg1:5583 -> Plopp02 / VK_DOWN at once); the game
    // itself stays unchanged and only the own slot's command is sent.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        g.setRandomEvents(false);
        Authority au(g, kSession);
        for (int guard = 0; guard < 400 && !(g.phase() == Game::Phase::Arrived && g.townAt(g.playerField(g.currentPlayer())) >= 0);
             ++guard) {
            if (g.phase() == Game::Phase::Arrived) g.endTurn();
            else if (g.phase() == Game::Phase::Roll) g.roll();
            else g.step(Direction::Right);
        }
        const int p = g.currentPlayer();
        const int town = g.townAt(g.playerField(p));
        CHECK(g.phase() == Game::Phase::Arrived && town >= 0);
        const std::string before = SaveCodec::encode(g);
        std::vector<std::pair<CommandKind, int>> sent;
        LocalInput own(au), other(au), host(au);
        own.setRemote([&](CommandKind k, int a, int) { sent.emplace_back(k, a); }, p);
        other.setRemote([&](CommandKind k, int a, int) { sent.emplace_back(k, a); }, (p + 1) % 2);
        CHECK(own.act(CommandKind::BuyProperty, 0) && own.predicted()
              && own.predicted()->economy().town(town).entries[0].owner == p);
        CHECK(sent.size() == 1 && sent[0].first == CommandKind::BuyProperty && sent[0].second == 0);
        CHECK(other.act(CommandKind::BuyProperty, 0) && other.predicted() && sent.size() == 1); // replayed: not sent
        CHECK(!own.act(CommandKind::BuyProperty, 9) && sent.size() == 2); // no such entry: Zaehler2 everywhere
        CHECK(!own.act(CommandKind::EndTurn) && !own.predicted()); // only the forced sale's EndTurn is read off
        CHECK(!own.act(CommandKind::Invest, 1000) && own.predicted()); // no offer
        CHECK(SaveCodec::encode(g) == before && au.revision() == 0); // the game itself is untouched
        CHECK(host.act(CommandKind::BuyProperty, 0) && !host.predicted() && au.revision() == 1); // decided here
        CHECK(g.economy().town(town).entries[0].owner == p);
        CHECK(!own.act(CommandKind::BuyProperty, 0)); // owned now: refused on the copy as at the host
    }
    // Round mp-net-parity6: the card shop's purchase and sale likewise (seg3:4823 / 4846 refuse
    // a purchase with a full hand or too little cash; a sale always succeeds, seg3:4943).
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        g.setRandomEvents(false);
        Authority au(g, kSession);
        for (int guard = 0; guard < 400 && !(g.phase() == Game::Phase::Arrived && g.atCardField()); ++guard) {
            if (g.phase() == Game::Phase::Arrived) g.endTurn();
            else if (g.phase() == Game::Phase::Roll) g.roll();
            else g.step(Direction::Right);
        }
        const int p = g.currentPlayer();
        CHECK(g.atCardField() && !g.cardOffers().empty());
        const std::string before = SaveCodec::encode(g);
        int sent = 0;
        LocalInput own(au), other(au);
        own.setRemote([&](CommandKind, int, int) { ++sent; }, p);
        other.setRemote([&](CommandKind, int, int) { ++sent; }, (p + 1) % 2);
        int slot = -1;
        for (int s = 0; s < 8 && slot < 0; ++s)
            if (g.cardTypeOfSlot(g.hand(p)[size_t(s)]) >= 0) slot = s;
        CHECK(slot >= 0);
        const int count = g.handCount(p);
        CHECK(own.act(CommandKind::SellCard, slot) && own.predicted() && own.predicted()->handCount(p) == count - 1);
        CHECK(other.act(CommandKind::SellCard, slot) && other.predicted() && sent == 1); // replayed: not sent
        const int cheap = g.cardOffers().front().type;
        const bool affordable = count < 8 && g.cash(p) >= cardBuyPrice(cheap);
        CHECK(own.act(CommandKind::BuyCard, cheap) == affordable && own.predicted() && sent == 2);
        if (affordable) CHECK(own.predicted()->handCount(p) == count + 1);
        CHECK(!own.act(CommandKind::SellCard, 8) && sent == 3); // no such slot: Zaehler2 everywhere
        CHECK(SaveCodec::encode(g) == before && au.revision() == 0); // the game itself is untouched
    }
    // Session rules (stage A3a): the record follows the game; a change is a host event.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Game d(g);
        Authority au(g, kSession);
        CHECK(au.rules() == SessionRules{});
        au.setTimeLimit(false); // unchanged: no event
        CHECK(au.revision() == 0);
        au.setTimeLimit(true);
        d.setTimeLimit(true);
        CHECK(au.revision() == 1 && au.rules().timeLimit && g.timeLimit());
        CHECK(!au.setMapCanvas(700) && au.revision() == 1); // rally.exe's 640 / 800 / 1024 only
        CHECK(au.setMapCanvas(640) && g.mapCanvas() == 640 && au.revision() == 2);
        d.setMapCanvas(640);
        au.setComputerExtraCards(true);
        d.setComputerExtraCards(true);
        au.setRandomEvents(false);
        d.setRandomEvents(false);
        au.setColorcycle(true); // OPTION's close: seg5:186A again, an event even unchanged
        d.setColorcycle(true);
        CHECK(au.revision() == 5 && SaveCodec::encode(g) == SaveCodec::encode(d));
        SessionRules expected;
        expected.mapCanvas = 640;
        expected.timeLimit = true;
        expected.computerExtraCards = true;
        expected.randomEvents = false;
        CHECK(au.rules() == expected);
        // A load brings the game's own values; resetControls reads them back.
        std::string error;
        CHECK(SaveCodec::decode(g, SaveCodec::encode(Game(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3)), error));
        au.resetControls();
        CHECK(!au.rules().computerExtraCards && au.rules().randomEvents && au.rules().mapCanvas == 640);
    }
    // Clock events count and raise the revision; their names.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const ClockEvent none = au.clock(ClockKind::FinishSpin); // nothing pending: result 0, no change
        CHECK(none.id == 1 && none.revision == 0 && none.result == 0 && !none.changed);
        const ClockEvent t = au.clock(ClockKind::TimeLimitSecond); // no timer running: -1, no change
        CHECK(t.id == 2 && t.revision == 0 && t.result == -1 && !t.changed);
        CHECK(au.submit(make(au, CommandKind::Roll)).accepted && au.revision() == 1);
        const ClockEvent spin = au.clock(ClockKind::FinishSpin); // no slot window here: no spin waits
        CHECK(spin.revision == au.revision());
        CHECK(std::string(clockKindName(ClockKind::ComputerCall)) == "ComputerCall");
        CHECK(std::string(clockKindName(ClockKind::BalanceFinish)) == "BalanceFinish");
    }
    // Slot ownership: a remote client's human slot takes only that client's commands.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer();
        CHECK(au.control(me).controller == Controller::LocalHuman && au.control(2).controller == Controller::Open);
        CHECK(!au.assignRemote(2, 4) && !au.assignRemote(me, kHostClient) && au.assignRemote(me, 4));
        CHECK(au.control(me).controller == Controller::RemoteHuman && au.control(me).client == 4);
        Command c = make(au, CommandKind::Roll);
        CHECK(c.client == 4);
        c.client = kHostClient;
        CHECK(au.submit(c).reason == Rejection::NotOwner);
        c.id = nextId++;
        c.client = 4;
        CHECK(au.submit(c).accepted && au.revision() == 1);
        CHECK(au.assignLocal(me) && au.control(me).controller == Controller::LocalHuman);
    }
    // A human slot the computer drives (Steuerlos keeps the human's control in the table,
    // seg2:0A2F): seg1:00D2 drops his input.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer();
        g.setComputer(me, true); // the status byte 2 without a change of the table
        Command roll = make(au, CommandKind::Roll);
        roll.client = kHostClient;
        const CommandResult r = au.submit(roll);
        CHECK(!r.accepted && r.reason == Rejection::ComputerTurn);
        au.resetControls();
        CHECK(au.control(me).controller == Controller::Computer);
        CHECK(au.submit(make(au, CommandKind::Roll)).reason == Rejection::NotOwner);
    }
    // Mitspieler (seg2:5E93) and the takeover (seg1:0253) change the table with the game.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer(), other = (me + 1) % 2;
        CHECK(au.submit(make(au, CommandKind::SwitchDriver, other)).accepted);
        CHECK(g.isComputer(other) && au.control(other).controller == Controller::Computer);
        CHECK(au.submit(make(au, CommandKind::SwitchDriver, me)).accepted);
        CHECK(g.isComputer(me) && au.control(me).controller == Controller::Computer);
        const CommandResult t = au.submit(make(au, CommandKind::TakeOverComputer));
        CHECK(t.accepted && !g.isComputer(me) && au.control(me).controller == Controller::LocalHuman);
        CHECK(au.revision() == 3);
    }
    // A network game (recomp): no Mitspieler, no takeover, no demo end, no rule change;
    // the remote's slot stays his, the host's commands for it are refused.
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 2, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer(), other = (me + 1) % 2;
        CHECK(au.assignRemote(other, 4));
        au.setNetworkGame(true);
        const CommandResult sw = au.submit(make(au, CommandKind::SwitchDriver, other));
        CHECK(!sw.accepted && sw.reason == Rejection::NetworkRule && !g.isComputer(other));
        CHECK(au.submit(make(au, CommandKind::SwitchDriver, 2)).reason == Rejection::NetworkRule);
        CHECK(au.submit(make(au, CommandKind::SwitchDriver, me)).reason == Rejection::NetworkRule);
        CHECK(au.control(other).controller == Controller::RemoteHuman && au.control(other).client == 4);
        CHECK(au.revision() == 0);
        Command forged = make(au, CommandKind::TakeOverComputer);
        forged.client = 4;
        CHECK(au.submit(forged).reason == Rejection::HostOnly); // a client never sends it
        const bool before = au.rules().timeLimit;
        CHECK(!au.setRule(RuleKind::TimeLimit, !before) && au.rules().timeLimit == before);
        CHECK(!au.setRule(RuleKind::ComputerExtraCards, 1) && !au.setRule(RuleKind::Colorcycle, 0));
        CHECK(au.revision() == 0 && std::string(rejectionName(Rejection::NetworkRule)) == "NetworkRule");
        au.setNetworkGame(false); // after the session: local rules again
        CHECK(au.setRule(RuleKind::TimeLimit, !before));
    }
    // The takeover of a computer in a network game (seg1:01D7 refused).
    {
        Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 50, 3);
        Authority au(g, kSession);
        const int me = g.currentPlayer();
        CHECK(au.submit(make(au, CommandKind::SwitchDriver, me)).accepted && g.isComputer(me));
        au.setNetworkGame(true);
        const CommandResult t = au.submit(make(au, CommandKind::TakeOverComputer));
        CHECK(!t.accepted && t.reason == Rejection::NetworkRule && g.isComputer(me));
        CHECK(au.submit(make(au, CommandKind::RequestDemoEnd)).reason == Rejection::NetworkRule);
    }
    // Names for reports.
    CHECK(std::string(commandKindName(CommandKind::TakeOverComputer)) == "TakeOverComputer");
    CHECK(std::string(rejectionName(Rejection::RefusedByRules)) == "RefusedByRules");

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
