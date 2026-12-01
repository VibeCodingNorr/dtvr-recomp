// SPDX-License-Identifier: GPL-3.0-only
// A computer's card shop plan in the card shop (seg3:4266, round computer-card-shop): the
// keys and waits of the replay against a model of the shop, seg3:4266's list checks, the
// pending plan of Game::setComputerShopWindow and its equivalence with the immediate path.
#include "computer_replay.hpp"
#include "game.hpp"
#include "save.hpp"
#include "shop_replay.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

// The shop's answer to the keys (card_shop_view.cpp): Return on the header opens the mode
// of DS:9C9A (seg3:4712 / 476A), Backspace leaves it (seg3:46D6).
struct Shop {
    CardShopState s;
    int header = 0, chosen = -1, returns = 0;
    void key(const CardShopOp& op) {
        switch (op.kind) {
        case CardShopOp::Back: s.modeOpen = false; break;
        case CardShopOp::Header: header = op.value; s.modeOpen = true; s.activeChoice = op.value; break;
        case CardShopOp::Card: chosen = op.value; break;
        case CardShopOp::CardReturn: ++returns; break;
        default: break;
        }
    }
};

struct Timed { uint32_t at; CardShopOp op; };

std::vector<Timed> run(std::vector<CardShopReplay::Entry> plan, Shop& shop, const ReplayTiming& t, int index = 2) {
    CardShopReplay r;
    r.start(std::move(plan), t, 0);
    std::vector<Timed> out;
    for (uint32_t now = 0; now < 60000 && r.active(); now += 10) {
        shop.s.entryIndex = index;
        const CardShopOp op = r.poll(now, shop.s);
        if (op.kind == CardShopOp::None) continue;
        out.push_back({now, op});
        shop.key(op);
    }
    CHECK(!r.active());
    return out;
}

} // namespace

static void keys() {
    ReplayTiming t;
    { // A sale, then a purchase: Verkaufen, the card, Return; Backspace, Kaufen, the card, Return.
        Shop shop;
        const auto ops = run({{1, 30}, {0, 22}}, shop, t);
        CHECK(ops.size() == 3 + 4 + 1);
        CHECK(ops[0].op.kind == CardShopOp::Header && ops[0].op.value == 1 && ops[0].at == 20); // one pass
        CHECK(ops[1].op.kind == CardShopOp::Card && ops[1].op.value == 2 && ops[1].at == 160);   // 0F60(250)
        CHECK(ops[2].op.kind == CardShopOp::CardReturn && ops[2].at == 300);                   // 0F60(250)
        CHECK(ops[3].op.kind == CardShopOp::Back && ops[3].at == 600);                         // 0EDE(500)
        CHECK(ops[4].op.kind == CardShopOp::Header && ops[4].op.value == 0 && ops[4].at == 740);
        CHECK(ops[5].op.kind == CardShopOp::Card && ops[5].at == 880);
        CHECK(ops[6].op.kind == CardShopOp::CardReturn && ops[6].at == 1020);
        CHECK(ops[7].op.kind == CardShopOp::Close && ops[7].at == 1020 + 300 + 240); // 0F60(400)
    }
    { // Two purchases: the Kaufen mode stays open, only the card and Return.
        Shop shop;
        const auto ops = run({{0, 22}, {0, 23}}, shop, t);
        CHECK(ops.size() == 3 + 2 + 1 && ops[3].op.kind == CardShopOp::Card && ops[3].at == 300 + 300);
    }
    { // An empty plan: seg6:0EDE(1000) (pause factor), then seg6:0F60(400) and DestroyWindow.
        Shop shop;
        const auto ops = run({}, shop, t);
        CHECK(ops.size() == 1 && ops[0].op.kind == CardShopOp::Close && ops[0].at == 20 + 620 + 240);
        ReplayTiming slow;
        slow.pauseFactor = 2.0;
        Shop other;
        const auto later = run({}, other, slow);
        CHECK(later.size() == 1 && later[0].at == 20 + 1240 + 240);
        ReplayTiming fast; // recomp: Computerzüge divides the waits
        fast.tempo = 4;
        Shop quick;
        const auto sooner = run({}, quick, fast);
        CHECK(sooner.size() == 1 && sooner[0].at == 230); // polled every 10 ms: 10 + 155 (+5) + 60
    }
    { // seg3:42CD / 42FD: an entry the shop cannot list ends the plan at once.
        Shop shop;
        const auto ops = run({{0, 22}, {0, 23}}, shop, t, -1);
        CHECK(ops.size() == 1 && ops[0].op.kind == CardShopOp::Close && ops[0].at == 20 + 240);
    }
    { // The pause factor stretches only the seg6:0EDE(500) after each Return.
        Shop shop;
        ReplayTiming slow;
        slow.pauseFactor = 3.0;
        const auto ops = run({{0, 22}, {0, 23}}, shop, slow);
        CHECK(ops.size() == 6 && ops[3].at == 300 + 920); // 1500 >> 5 = 46 passes
    }
}

// A ring of 13 fields: card fields (kind 5) on the even fields, yellow (kind 3) between;
// London (kind 6) at 0 and Rom (kind 6) at 12.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = uint16_t(i % 2 ? 3 : 5);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].x = 0; towns[0].name = "London";
    towns[1].x = 120; towns[1].name = "Rom";
    return b;
}

static int shops = 0, purchases = 0, sales = 0, cutShort = 0;

static void stepwiseTurn(Game& g) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard) {
        if (g.computerCard().slot >= 0) {
            CHECK(g.pressComputerCard());
        } else if (g.computerShop().pending) {
            CHECK(g.computerTurnRunning() && !g.computerAdvance());
            ++shops;
            const size_t planned = g.computerShop().actions.size();
            size_t played = 0;
            for (; g.computerShopIndex() >= 0; ++played) { // seg3:42A9 ff. until the plan ends
                const AiAction a = g.computerShop().actions[g.computerShop().next];
                CHECK(a.kind != 0 || g.computerShopIndex() > 0); // seg3:42FB: index 0 ends it
                (a.kind ? sales : purchases) += g.pressComputerShopAction();
            }
            cutShort += played < planned;
            g.closeComputerShop();
            CHECK(!g.computerShop().pending);
        } else if (!g.computerAdvance() && !g.computerTurnRunning()) {
            g.runComputerTurn();
        }
    }
}

static void stepwiseTurnPlain(Game& g) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard)
        if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
}

static void equivalence() {
    for (uint16_t seed = 1; seed <= 16; ++seed) {
        std::vector<Town> towns;
        const Board b = ring(towns);
        const std::array<uint8_t, kPlayerSlots> slots{2, 2, 2, 0, 0, 0, 0, 0};
        Game plain(b, towns, slots, 50, seed);
        Game shown(b, towns, slots, 50, seed);
        shown.setComputerCardWindow(true);
        shown.setComputerShopWindow(true);
        bool same = true;
        for (int turn = 0; turn < 80 && same && plain.phase() != Game::Phase::GameOver; ++turn) {
            stepwiseTurnPlain(plain);
            stepwiseTurn(shown);
            same = SaveCodec::encode(plain) == SaveCodec::encode(shown);
        }
        CHECK(same);
    }
    std::printf("card shops: %d, purchases %d, sales %d, plans ended early %d\n", shops, purchases, sales, cutShort);
    CHECK(shops > 0 && purchases > 0 && sales > 0);
}

static void listCheck() {
    // seg3:420D returns 0 for a missing card and for the first one alike; seg3:42FB ends
    // the plan on 0 for Kaufen, so the first offer is never bought by a computer's plan.
    std::vector<Town> towns;
    const Board b = ring(towns);
    Game g(b, towns, std::array<uint8_t, kPlayerSlots>{2, 2, 0, 0, 0, 0, 0, 0}, 50, 3);
    g.setComputerShopWindow(true);
    for (int i = 0; i < 4000 && !g.computerShop().pending; ++i)
        if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
    CHECK(g.computerShop().pending);
    const auto offers = cardShopOffers(g.deck());
    CHECK(offers.size() >= 2);
    CHECK(g.shopIndex({0, offers[0].type}) == -1);
    CHECK(g.shopIndex({0, offers[1].type}) == 1);
    int missing = -1;
    for (int type = 0; type < kCardTypes && missing < 0; ++type) {
        bool offered = false;
        for (const CardOffer& o : offers) offered |= o.type == type;
        if (!offered) missing = type;
    }
    if (missing >= 0) CHECK(g.shopIndex({0, missing}) == -1);
    // Verkaufen: the index among the occupied hand slots, 0 for a card not in the hand.
    const int p = g.currentPlayer();
    std::vector<int> hand;
    for (uint8_t slot : g.hand(p))
        if (g.deck().typeOfSlot(slot) >= 0) hand.push_back(g.deck().typeOfSlot(slot));
    if (hand.empty()) CHECK(g.shopIndex({1, 0}) == -1);
    else CHECK(g.shopIndex({1, hand.back()}) >= 0 && g.shopIndex({1, 99}) == 0);
}

static void takeover() {
    bool found = false;
    for (uint16_t seed = 1; seed <= 60 && !found; ++seed) {
        std::vector<Town> towns;
        const Board b = ring(towns);
        Game g(b, towns, std::array<uint8_t, kPlayerSlots>{2, 1, 0, 0, 0, 0, 0, 0}, 50, seed);
        g.setComputerShopWindow(true);
        for (int i = 0; i < 400 && !g.computerShop().pending && g.isComputer(g.currentPlayer()); ++i)
            if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
        if (!g.computerShop().pending || g.computerShopIndex() < 0) continue;
        CHECK(g.takeOverComputer());
        CHECK(g.computerShop().pending && g.computerTurnRunning());
        g.pressComputerShopAction(); // seg3:4266 goes on for the human
        CHECK(g.computerShop().next == 1);
        g.closeComputerShop();
        CHECK(!g.computerTurnRunning() && !g.computerAdvance());
        CHECK(g.phase() == Game::Phase::Arrived); // the human ends the stop himself
        found = true;
    }
    CHECK(found);
}

int main() {
    keys();
    equivalence();
    listCheck();
    takeover();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("computer-shop-test: OK");
    return failures ? 1 : 0;
}
