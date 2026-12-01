// SPDX-License-Identifier: GPL-3.0-only
// Every clock kind through the host's clock against the direct Game call (stages A3a / A4):
// scripted games with the window flow switches on (slot window, Return arrival, STAT, year
// balance, the computers' card, town, shop and sale windows) collect a state where each
// kind is due; there Authority::clock and the direct call must give the same snapshot hash
// and result, and a changing step one revision. A Risiko state is also taken through a
// snapshot round trip.
#include "authority.hpp"
#include "snapshot.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 21;

Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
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

int direct(Game& g, const ClockStep& s) {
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
    case ClockKind::ComputerCall: return g.statementFinish(); // the STAT timeout used below
    }
    return 0;
}

// The kinds due in this state.
std::vector<ClockKind> due(const Game& g) {
    std::vector<ClockKind> k;
    if (g.spinPending()) k.push_back(ClockKind::FinishSpin);
    if (g.lastFieldPending()) k.push_back(ClockKind::SettleLastField);
    if (g.flightReturnPending()) k.push_back(ClockKind::FlightReturn);
    if (g.phase() == Game::Phase::Arrived && !g.isComputer(g.currentPlayer()) && !g.yellowCardPending())
        k.push_back(ClockKind::AutoEndTurn);
    if (g.timeLimitRunning()) k.push_back(ClockKind::TimeLimitSecond);
    if (g.phase() == Game::Phase::Risiko) k.push_back(ClockKind::RisikoTick);
    if (g.computerControls() || g.computerTurnRunning()) {
        k.push_back(ClockKind::ComputerAdvance);
        k.push_back(ClockKind::RunComputerTurn);
    }
    if (g.computerCard().slot >= 0) { k.push_back(ClockKind::PressComputerCard); k.push_back(ClockKind::DropComputerCard); }
    if (g.computerTown().pending)
        for (ClockKind x : {ClockKind::PressComputerTown, ClockKind::SkipComputerTown, ClockKind::CloseComputerTown}) k.push_back(x);
    if (g.computerShop().pending)
        for (ClockKind x : {ClockKind::PressComputerShop, ClockKind::SkipComputerShop, ClockKind::CloseComputerShop}) k.push_back(x);
    if (g.computerSale().pending)
        for (ClockKind x : {ClockKind::PressComputerSale, ClockKind::SkipComputerSale, ClockKind::CloseComputerSale}) k.push_back(x);
    if (g.phase() == Game::Phase::Balance)
        for (ClockKind x : {ClockKind::BalanceAnnounce, ClockKind::BalanceSpeak, ClockKind::BalanceClose, ClockKind::BalanceFinish})
            k.push_back(x);
    if (g.phase() == Game::Phase::Statement && g.isComputer(Authority::actingSlot(g))) k.push_back(ClockKind::ComputerCall);
    return k;
}

ClockStep stepOf(ClockKind k) {
    return k == ClockKind::ComputerCall ? ClockStep{k, CommandKind::CloseStatement, 0, -1} : ClockStep{k, CommandKind::Roll, 0, -1};
}

uint64_t nextId = 1;
Command make(const Authority& au, CommandKind kind, int a = 0, int b = -1) {
    Command c;
    c.session = kSession;
    c.id = nextId++;
    c.expectedRevision = au.revision();
    c.slot = Authority::actingSlot(au.game());
    c.client = kHostClient;
    c.kind = kind;
    c.a = a;
    c.b = b;
    return c;
}

// A clock or command step that keeps the game going (the clock first where it is due).
void play(Authority& au, std::minstd_rand& r) {
    const Game& g = au.game();
    auto pick = [&](int n) { return int(r() % uint32_t(n)); };
    using K = CommandKind;
    const std::vector<ClockKind> clock = due(g);
    const bool human = !g.isComputer(Authority::actingSlot(g)) && g.phase() != Game::Phase::Balance;
    if (!clock.empty() && (!human || pick(2))) {
        ClockKind k = clock.front();
        if (g.computerTown().pending) k = g.computerTown().next < g.computerTown().actions.size() ? ClockKind::PressComputerTown : ClockKind::CloseComputerTown;
        else if (g.computerShop().pending) k = g.computerShop().next < g.computerShop().actions.size() ? ClockKind::PressComputerShop : ClockKind::CloseComputerShop;
        else if (g.computerSale().pending) k = g.computerSale().next < g.computerSale().list.size() ? ClockKind::PressComputerSale : ClockKind::CloseComputerSale;
        else if (g.computerCard().slot >= 0) k = ClockKind::PressComputerCard;
        else if (g.phase() == Game::Phase::Balance) {
            if (au.clock(ClockKind::BalanceAnnounce).result) return;
            if (au.clock(ClockKind::BalanceSpeak).result) return;
            au.clock(ClockKind::BalanceClose);
            k = ClockKind::BalanceFinish;
        } else if (k == ClockKind::ComputerAdvance && au.clock(k).result) return;
        else if (k == ClockKind::ComputerAdvance) k = ClockKind::RunComputerTurn;
        au.clock(stepOf(k));
        return;
    }
    if (!human) return;
    const int me = g.currentPlayer();
    if (g.phase() == Game::Phase::Statement) { au.submit(make(au, K::CloseStatement)); return; }
    if (g.phase() == Game::Phase::Risiko) { au.submit(make(au, pick(2) ? K::RisikoPress : K::RisikoStop)); return; }
    if (g.obstacleQuestion().card >= 0) { au.submit(make(au, K::AnswerObstacle, pick(2))); return; }
    if (g.investmentOffer() != EventKind::None) { au.submit(make(au, K::DeclineInvestment)); return; }
    if (g.yellowCardPending()) { au.submit(make(au, K::DiscardForCard, pick(8))); return; }
    if (g.forcedSale()) { au.submit(make(au, K::ForcedSell, pick(7), pick(4))); au.submit(make(au, K::EndTurn)); return; }
    if (g.phase() == Game::Phase::Roll) {
        for (int slot = 0; slot < 8; ++slot) { // Risiko (26), the "n Felder" cards (29-34, TimeOut) and Flugzeug (seg3:31D5)
            const int type = g.deck().typeOfSlot(g.hand(me)[size_t(slot)]);
            if (type == 26 || (type >= 29 && type <= 34)) { au.submit(make(au, K::PlayCard, slot, -1)); return; }
            if (cardKind(type) == CardKind::Flugzeug) { au.submit(make(au, K::PlayCard, slot, pick(int(g.economy().townCount())))); return; }
        }
        au.submit(make(au, K::Roll));
        return;
    }
    if (g.phase() == Game::Phase::Move) {
        au.submit(g.arrivalDue() ? make(au, K::PressReturn, 1) : make(au, K::Step, pick(3) ? 2 : 4));
        return;
    }
    if (g.atCardField() && pick(2)) {
        const auto offers = g.cardOffers();
        if (!offers.empty()) au.submit(make(au, K::BuyCard, offers[size_t(pick(int(offers.size())))].type));
    }
    au.submit(make(au, pick(3) ? K::EndTurn : K::BuyProperty, pick(4)));
}

std::unique_ptr<Game> fresh(const Board& board, const std::vector<Town>& towns,
                            const std::array<uint8_t, kPlayerSlots>& slots, uint16_t seed) {
    std::unique_ptr<Game> g(new Game(board, towns, slots, 30, seed));
    g->setSpinPresentation(true);
    g->setArrivalConfirm(true);
    g->setStatementWindow(true);
    g->setBalanceWindow(true);
    g->setComputerCardWindow(true);
    g->setComputerTownWindow(true);
    g->setComputerShopWindow(true);
    g->setComputerSaleWindow(true);
    g->setTimeLimit(true); // [Setup] TimeOut: the "n Felder" cards start the timer (seg2:3ABD)
    return g;
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    std::array<int, kClockKinds> checked{};
    std::unique_ptr<Game> risiko, moving;
    for (uint16_t seed = 1; seed <= 10; ++seed) {
        const std::array<uint8_t, kPlayerSlots> slots{1, uint8_t(seed % 3 ? 2 : 1), 2, 0, 0, 0, 0, 0};
        std::unique_ptr<Game> game = fresh(board, towns, slots, seed);
        Authority au(*game, kSession);
        std::minstd_rand r(seed * 131u + 3u);
        for (int i = 0; i < 3000 && game->phase() != Game::Phase::GameOver; ++i) {
            if (!risiko && game->phase() == Game::Phase::Risiko) risiko.reset(new Game(*game));
            if (!moving && game->phase() == Game::Phase::Move && !game->isComputer(game->currentPlayer())
                && !game->lastFieldPending())
                moving.reset(new Game(*game));
            for (ClockKind k : due(*game)) {
                if (checked[size_t(k)] >= 3) continue; // three states per kind are enough
                ++checked[size_t(k)];
                Game a(*game), d(*game);
                Authority ha(a, kSession);
                const uint64_t revision = ha.revision();
                const ClockEvent e = ha.clock(stepOf(k));
                const int result = direct(d, stepOf(k));
                CHECK(e.result == result);
                CHECK(SnapshotCodec::hash(a) == SnapshotCodec::hash(d));
                CHECK(ha.revision() == revision + (e.changed ? 1 : 0));
                if (SnapshotCodec::hash(a) != SnapshotCodec::hash(d))
                    std::fprintf(stderr, "seed %u: %s differs\n", unsigned(seed), clockKindName(k));
            }
            play(au, r);
            game->takeNotices();
            game->takeSounds();
            game->takeFilms();
            game->takeMusic();
        }
        std::printf("seed %u: month %d, phase %d, revision %llu\n", unsigned(seed), game->calendar().month,
                    int(game->phase()), (unsigned long long)au.revision());
    }
    // Built states for the two kinds the scripted games did not reach. FlightReturn: the
    // Return Flugzeug posts (seg3:3361) pending on a human's move (the snapshot's flag).
    auto compare = [&](const Game& state, const ClockStep& step) {
        Game a(state), d(state);
        Authority ha(a, kSession);
        const ClockEvent e = ha.clock(step);
        const int result = step.kind == ClockKind::ComputerCall ? (d.declineInvestment(), 1) : direct(d, step);
        CHECK(e.result == result && e.changed && ha.revision() == 1);
        CHECK(SnapshotCodec::hash(a) == SnapshotCodec::hash(d));
        ++checked[size_t(step.kind)];
    };
    CHECK(moving != nullptr);
    if (moving) {
        std::string text = SnapshotCodec::encode(*moving), error;
        const size_t at = text.find("\nflags ");
        std::vector<std::string> w;
        size_t end = text.find('\n', at + 1);
        std::string line = text.substr(at + 1, end - at - 1), word;
        for (size_t i = 0, j; i < line.size(); i = j + 1) {
            j = line.find(' ', i);
            if (j == std::string::npos) j = line.size();
            w.push_back(line.substr(i, j - i));
        }
        w[9] = "1"; // flags: ... lastFieldPending flightReturn (the ninth value)
        line.clear();
        for (size_t i = 0; i < w.size(); ++i) line += (i ? " " : "") + w[i];
        text.replace(at + 1, end - at - 1, line);
        Game flying(*moving);
        CHECK(SnapshotCodec::decode(flying, text, error) && flying.flightReturnPending());
        compare(flying, stepOf(ClockKind::FlightReturn));
    }
    // ComputerCall: the window's timeout declines a computer's investment offer (seg6:0FB4).
    {
        const std::array<uint8_t, kPlayerSlots> slots{2, 1, 0, 0, 0, 0, 0, 0};
        Game g(board, towns, slots, 0, 1);
        g.setRandomEvents(false);
        g.triggerEvent(EventKind::Professor);
        g.setInvestmentWindow(true);
        CHECK(g.isComputer(g.currentPlayer()) && g.investmentOffer() == EventKind::Professor);
        compare(g, ClockStep{ClockKind::ComputerCall, CommandKind::DeclineInvestment, 0, -1});
    }
    std::printf("checked:");
    for (int k = 0; k < kClockKinds; ++k) std::printf(" %s %d", clockKindName(ClockKind(k)), checked[size_t(k)]);
    std::printf("\n");
    for (int k = 0; k < kClockKinds; ++k)
        if (!checked[size_t(k)]) {
            std::fprintf(stderr, "no state for %s\n", clockKindName(ClockKind(k)));
            ++failures;
        }
    // A Risiko state through the snapshot round trip.
    CHECK(risiko != nullptr);
    if (risiko) {
        std::unique_ptr<Game> copy = fresh(board, towns, std::array<uint8_t, kPlayerSlots>{1, 2, 2, 0, 0, 0, 0, 0}, 1);
        std::string error;
        CHECK(SnapshotCodec::decode(*copy, SnapshotCodec::encode(*risiko), error));
        CHECK(copy->phase() == Game::Phase::Risiko && SnapshotCodec::hash(*copy) == SnapshotCodec::hash(*risiko));
        CHECK(copy->risiko().level == risiko->risiko().level && copy->risiko().firstWait == risiko->risiko().firstWait);
        for (int i = 0; i < 20 && copy->phase() == Game::Phase::Risiko; ++i) { // and it goes on alike
            CHECK(copy->risikoTick() == risiko->risikoTick());
            CHECK(SnapshotCodec::hash(*copy) == SnapshotCodec::hash(*risiko));
        }
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
