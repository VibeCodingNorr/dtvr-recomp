// SPDX-License-Identifier: GPL-3.0-only
// A computer's forced sale in the statistics (seg1:50D1, round computer-forced-sale): the
// fixed opening and the row walk of the replay against a model of the window, the pending
// list of Game::setComputerSaleWindow and its equivalence with the immediate path.
#include "computer_replay.hpp"
#include "game.hpp"
#include "sale_replay.hpp"
#include "save.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

// The statistics' answer to the keys (estates_view.cpp, seg1:58EF / 591B / 5676 / 5963 /
// 5AA0): header focus 0..3 with wrap, Return on 2 steps the sort, on 0 the sale mode with
// the first visible row; in it Up / Down stop at the ends; a sale removes the row.
struct Statistics {
    int focus = 0, sort = 1, rows = 5;
    bool sale = false;
    ForcedSaleState s;
    std::vector<int> targets; // the row of each plan entry, -1 not listed
    size_t next = 0;
    void update() {
        s.count = rows;
        s.target = next < targets.size() ? targets[next] : -1;
    }
    void key(const ForcedSaleOp& op) {
        switch (op.kind) {
        case ForcedSaleOp::Right: focus = focus >= 3 ? 0 : focus + 1; break;
        case ForcedSaleOp::Left: focus = focus > 0 ? focus - 1 : 3; break;
        case ForcedSaleOp::Return:
            if (focus == 2) sort = (sort + 1) % 3;
            if (focus == 0 && rows > 0) { sale = true; s.row = 0; }
            break;
        case ForcedSaleOp::Down: if (s.row < rows - 1) ++s.row; break;
        case ForcedSaleOp::Up: if (s.row == 0xFF) s.row = 0; else if (s.row > 0) --s.row; break;
        case ForcedSaleOp::RowReturn:
            --rows;
            ++next;
            if (s.row >= rows) s.row = rows - 1;
            break;
        default: break;
        }
    }
};

struct Timed { uint32_t at; ForcedSaleOp op; };

std::vector<Timed> run(Statistics& w, const ReplayTiming& t, size_t entries) {
    ForcedSaleReplay r;
    r.start(entries, t, 0);
    std::vector<Timed> out;
    for (uint32_t now = 0; now < 60000 && r.active(); now += 10) {
        w.update();
        const ForcedSaleOp op = r.poll(now, w.s);
        if (op.kind == ForcedSaleOp::None) continue;
        out.push_back({now, op});
        w.key(op);
    }
    CHECK(!r.active());
    return out;
}

} // namespace

static void keys() {
    ReplayTiming t;
    { // The opening: focus to the sort order, two steps of it (1 -> 2 -> 0, by value), back to
      // Verkaufen and into the sale mode; then the rows 2 and (after the sale) 0.
        Statistics w;
        w.targets = {2, 0};
        const auto ops = run(w, t, 2);
        CHECK(ops.size() == 7 + 2 + 1 + 2 + 1 + 1);
        const ForcedSaleOp::Kind opening[] = {ForcedSaleOp::Right, ForcedSaleOp::Right, ForcedSaleOp::Return,
                                              ForcedSaleOp::Return, ForcedSaleOp::Left, ForcedSaleOp::Left,
                                              ForcedSaleOp::Return};
        for (int i = 0; i < 7 && size_t(i) < ops.size(); ++i) CHECK(ops[size_t(i)].op.kind == opening[i]);
        CHECK(w.sort == 0 && w.focus == 0);
        CHECK(ops[0].at == 20 + 620); // one pass, seg6:0EDE(1000)
        CHECK(ops[1].at == 640 + 240 && ops[2].at == 880 + 240); // 0F60(400): 12 passes
        CHECK(ops[3].at == 1120 + 560 && ops[4].at == 1680 + 500); // 0F60(900) 28, 0F60(800) 25
        CHECK(ops[6].at == 2180 + 240 + 240);
        CHECK(ops[7].op.kind == ForcedSaleOp::Down && ops[7].at == 2660 + 740); // 0F60(1200): 37 passes
        CHECK(ops[8].op.kind == ForcedSaleOp::Down && ops[8].at == 3400 + 200); // 0F60(350): 10 passes
        CHECK(ops[9].op.kind == ForcedSaleOp::RowReturn && ops[9].at == 3600 + 200 + 360); // 0F60(600): 18
        CHECK(ops[10].op.kind == ForcedSaleOp::Up && ops[10].at == ops[9].at + 420); // 0F60(700): 21
        CHECK(ops[12].op.kind == ForcedSaleOp::RowReturn);
        CHECK(ops[13].op.kind == ForcedSaleOp::Close && ops[13].at == ops[12].at + 420 + 300); // 0EDE(500)
    }
    { // An empty list: seg6:0EDE(1000), then seg6:0EDE(500) and DestroyWindow, no key.
        Statistics w;
        const auto ops = run(w, t, 0);
        CHECK(ops.size() == 1 && ops[0].op.kind == ForcedSaleOp::Close && ops[0].at == 20 + 620 + 300);
        ReplayTiming slow;
        slow.pauseFactor = 2.0; // only the seg6:0EDE waits
        Statistics v;
        const auto later = run(v, slow, 0);
        CHECK(later.size() == 1 && later[0].at == 20 + 1240 + 620);
    }
    { // An entry not in the list ends the plan (seg1:5261); a row out of reach after
      // count + 5 keys too (seg1:52CA).
        Statistics w;
        w.targets = {-1, 0};
        const auto ops = run(w, t, 2);
        CHECK(ops.size() == 8 && ops.back().op.kind == ForcedSaleOp::Close);
        Statistics far;
        far.rows = 3;
        far.targets = {7};
        const auto walk = run(far, t, 1);
        CHECK(walk.size() == 7 + 8 + 1 && walk.back().op.kind == ForcedSaleOp::Close);
    }
    { // The wait inside the window's answer (seg1:5896) delays the executor's next step.
        ForcedSaleReplay r;
        r.start(0, t, 0);
        ForcedSaleState s;
        CHECK(r.poll(20, s).kind == ForcedSaleOp::None); // the 0EDE(1000) starts
        r.addWait(passWait(0x2EE));                      // 23 passes
        CHECK(r.poll(640, s).kind == ForcedSaleOp::None && r.poll(1099, s).kind == ForcedSaleOp::None);
        CHECK(r.poll(1100, s).kind == ForcedSaleOp::None && r.poll(1400, s).kind == ForcedSaleOp::Close);
    }
}

// The town ring of computer_town_test with expensive properties and red fields (kind 2)
// between the towns, so computers buy, fall into debt and must sell.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    towns.clear();
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = uint16_t(i % 2 ? 2 : 4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(9000 + 3000 * e + 500 * i);
            t.entries[size_t(e)].words = {uint16_t(2 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

static int saleWindows = 0, sold = 0;

static void stepwiseTurn(Game& g) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard) {
        if (g.computerCard().slot >= 0) {
            g.pressComputerCard();
        } else if (g.computerTown().pending) {
            while (g.computerTown().next < g.computerTown().actions.size()) g.pressComputerTownAction();
            g.closeComputerTown();
        } else if (g.computerShop().pending) {
            while (g.computerShopIndex() >= 0) g.pressComputerShopAction();
            g.closeComputerShop();
        } else if (g.computerSale().pending) {
            CHECK(g.computerTurnRunning() && !g.computerAdvance() && g.forcedSale());
            ++saleWindows;
            while (g.computerSale().next < g.computerSale().list.size()) sold += g.pressComputerSaleAction();
            CHECK(!g.forcedSaleLocked()); // seg5:962A sells until the cash is no longer negative
            g.closeComputerSale();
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
    for (uint16_t seed = 1; seed <= 24; ++seed) {
        std::vector<Town> towns;
        const Board b = ring(towns);
        const std::array<uint8_t, kPlayerSlots> slots{2, 2, 2, 0, 0, 0, 0, 0};
        Game plain(b, towns, slots, 50, seed);
        Game shown(b, towns, slots, 50, seed);
        shown.setComputerCardWindow(true);
        shown.setComputerTownWindow(true);
        shown.setComputerShopWindow(true);
        shown.setComputerSaleWindow(true);
        bool same = true;
        for (int turn = 0; turn < 120 && same && plain.phase() != Game::Phase::GameOver; ++turn) {
            stepwiseTurnPlain(plain);
            stepwiseTurn(shown);
            same = SaveCodec::encode(plain) == SaveCodec::encode(shown);
        }
        CHECK(same);
    }
    std::printf("forced sales: %d windows, %d entries sold\n", saleWindows, sold);
    CHECK(saleWindows > 0 && sold > 0);
}

int main() {
    keys();
    equivalence();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("computer-sale-test: OK");
    return failures ? 1 : 0;
}
