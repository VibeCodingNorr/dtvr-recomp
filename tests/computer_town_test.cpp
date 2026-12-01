// SPDX-License-Identifier: GPL-3.0-only
// A computer's town plan in the town dialog (seg1:49D4, round computer-town-dialog): the
// keys and waits of the replay against a model of the dialog, the pending plan of
// Game::setComputerTownWindow and its equivalence with the immediate path.
#include "computer_replay.hpp"
#include "game.hpp"
#include "save.hpp"
#include "town_replay.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

// What the dialog does with the keys (estates_view.cpp): Return on the header opens a tab
// with the first visible row selected (seg1:543E), arrows wrap (seg1:5942 / 5A7F), a
// successful purchase sends VK_DOWN (seg1:55A5), Backspace leaves the tab (seg1:537F).
struct Dialog {
    int rows = 6;
    TownDialogState s;
    int pressedRow = -1;
    void key(const TownReplayOp& op) {
        switch (op.kind) {
        case TownReplayOp::Back: s.tabOpen = false; s.row = 0xFF; break;
        case TownReplayOp::Header:
            if (op.value == 2) { s.cardWindowOpen = true; break; }
            s.tabOpen = true; s.activeItem = op.value; s.row = 0; break;
        case TownReplayOp::Down: s.row = (s.row + 1) % rows; break;
        case TownReplayOp::Up: s.row = (s.row + rows - 1) % rows; break;
        case TownReplayOp::RowReturn: pressedRow = s.row; s.row = (s.row + 1) % rows; break;
        case TownReplayOp::CardSpace: // a discount card: mode set, back to the posted Return on Kaufen
            s.cardWindowOpen = false; s.cardModeSet = true; s.tabOpen = true; s.activeItem = 0; s.row = 0; break;
        default: break;
        }
    }
};

struct Timed { uint32_t at; TownReplayOp op; };

std::vector<Timed> run(std::vector<TownDialogReplay::Entry> plan, Dialog& d, const ReplayTiming& t) {
    TownDialogReplay r;
    r.start(std::move(plan), t, 0);
    std::vector<Timed> out;
    for (uint32_t now = 0; now < 60000 && r.active(); now += 10) {
        const TownReplayOp op = r.poll(now, d.s);
        if (op.kind == TownReplayOp::None) continue;
        out.push_back({now, op});
        d.key(op);
    }
    CHECK(!r.active());
    return out;
}

} // namespace

static void keys() {
    ReplayTiming t;
    { // Two purchases from no tab: Header 0, arrows to row 3, Return; arrows back to row 1.
        Dialog d;
        const auto ops = run({{0, 3}, {0, 1}}, d, t);
        CHECK(ops.size() == 1 + 3 + 1 + 3 + 1 + 1);
        CHECK(ops[0].op.kind == TownReplayOp::Header && ops[0].op.value == 0 && ops[0].at == 20); // one pass
        CHECK(ops[1].op.kind == TownReplayOp::Down && ops[1].at == 20 + 620);  // seg6:0F60(1000): 31 passes
        CHECK(ops[2].op.kind == TownReplayOp::Down && ops[2].at == 640 + 140); // seg6:0EDE(250): 7 passes
        CHECK(ops[4].op.kind == TownReplayOp::RowReturn && ops[4].op.value == 3 && ops[4].at == 920 + 140 + 140);
        // seg6:0F60(500) after the Return; the row went on to 4 (VK_DOWN): three Up to row 1.
        CHECK(ops[5].op.kind == TownReplayOp::Up && ops[5].at == 1200 + 300);
        CHECK(ops[8].op.kind == TownReplayOp::RowReturn && ops[8].op.value == 1);
        // 0xFF: seg6:0EDE(1000), DestroyWindow.
        CHECK(ops[9].op.kind == TownReplayOp::Close && ops[9].at == ops[8].at + 300 + 620);
    }
    { // The other tab is open: VK_BACK, seg6:0F60(800), header, seg6:0F60(500).
        Dialog d;
        d.s.tabOpen = true;
        d.s.activeItem = 1;
        d.s.row = 0;
        const auto ops = run({{0, 0}}, d, t);
        CHECK(ops.size() == 4);
        CHECK(ops[0].op.kind == TownReplayOp::Back && ops[0].at == 20);
        CHECK(ops[1].op.kind == TownReplayOp::Header && ops[1].at == 20 + 500); // 800 >> 5 = 25 passes
        CHECK(ops[2].op.kind == TownReplayOp::RowReturn && ops[2].at == 520 + 300 + 140);
    }
    { // A card first: Karte, seg3:4161 (focus, 0F60(1500), Space), DS:3FC6, 0F60(900), then the row.
        Dialog d;
        const auto ops = run({{2, 5}, {0, 2}}, d, t);
        CHECK(ops.size() == 1 + 2 + 2 + 1 + 1);
        CHECK(ops[0].op.kind == TownReplayOp::Header && ops[0].op.value == 2);
        CHECK(ops[1].op.kind == TownReplayOp::CardFocus && ops[1].op.value == 5 && ops[1].at == 640);
        CHECK(ops[2].op.kind == TownReplayOp::CardSpace && ops[2].at == 640 + 920);
        // One pass to the DS:3FC6 test, 0F60(900) = 28 passes; the Kaufen tab is open already.
        CHECK(ops[3].op.kind == TownReplayOp::Down && ops[3].at == 1560 + 20 + 560);
        CHECK(ops[5].op.kind == TownReplayOp::RowReturn && ops[5].op.value == 2);
        CHECK(ops[6].op.kind == TownReplayOp::Close);
    }
    { // An empty plan: only seg6:0EDE(1000) with the pause factor, then DestroyWindow.
        Dialog d;
        ReplayTiming slow;
        slow.pauseFactor = 2.0;
        const auto ops = run({}, d, slow);
        CHECK(ops.size() == 1 && ops[0].op.kind == TownReplayOp::Close && ops[0].at == 20 + 1240);
        ReplayTiming fast; // recomp: Computerzüge divides the waits
        fast.tempo = 2;
        Dialog e;
        const auto quick = run({}, e, fast);
        CHECK(quick.size() == 1 && quick[0].at == 10 + 310);
    }
    { // A row never reached: 20 arrows (seg1:4B22), then the end as at 0xFF (seg1:4B80).
        Dialog d;
        d.rows = 1; // the arrows do not move the selection
        const auto ops = run({{0, 4}, {0, 0}}, d, t);
        CHECK(ops.size() == 1 + 20 + 1 && ops.back().op.kind == TownReplayOp::Close);
    }
    { // No card window to press in (recomp): the entry is dropped, the plan goes on.
        Dialog d;
        TownDialogReplay r;
        r.start({{2, 1}}, t, 0);
        TownReplayOp op;
        uint32_t now = 0;
        for (; now < 5000 && op.kind == TownReplayOp::None; now += 10) op = r.poll(now, d.s);
        CHECK(op.kind == TownReplayOp::Header && op.value == 2);
        op = {};
        for (; now < 5000 && op.kind == TownReplayOp::None; now += 10) op = r.poll(now, d.s);
        CHECK(op.kind == TownReplayOp::CardMissing && r.entry() == 1);
    }
}

// A ring of 13 fields: towns (kind 4) on the even fields with four properties each, cards
// (yellow, kind 3) between them; London (kind 6) at 0 and Rom (kind 6) at 12.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    towns.clear();
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = uint16_t(i % 2 ? 3 : 4);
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

static int townDialogs = 0, townActions = 0, cardsInTown = 0;

// The window's path: the card press and the town plan wait for their windows.
static void stepwiseTurn(Game& g) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard) {
        if (g.computerCard().slot >= 0) {
            CHECK(g.pressComputerCard());
        } else if (g.computerTown().pending) {
            CHECK(g.computerTurnRunning() && !g.computerAdvance());
            ++townDialogs;
            const Game::ComputerTown plan = g.computerTown();
            for (size_t i = 0; i < plan.actions.size(); ++i) {
                cardsInTown += plan.actions[i].kind == 2;
                g.pressComputerTownAction();
                ++townActions;
            }
            CHECK(!g.pressComputerTownAction()); // the plan is used up
            g.closeComputerTown();
            CHECK(!g.computerTown().pending);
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
        shown.setComputerTownWindow(true);
        bool same = true;
        for (int turn = 0; turn < 80 && same && plain.phase() != Game::Phase::GameOver; ++turn) {
            stepwiseTurnPlain(plain);
            stepwiseTurn(shown);
            same = SaveCodec::encode(plain) == SaveCodec::encode(shown);
        }
        CHECK(same);
    }
    std::printf("town dialogs: %d, actions %d (cards %d)\n", townDialogs, townActions, cardsInTown);
    CHECK(townDialogs > 0 && townActions > 0 && cardsInTown > 0);
}

static void takeover() {
    // seg1:49D4 has no seg2:5C02 test: a takeover leaves the plan to the dialog; the
    // human then goes on with his stop himself (no computer stop after the dialog).
    bool found = false;
    for (uint16_t seed = 1; seed <= 60 && !found; ++seed) {
        std::vector<Town> towns;
        const Board b = ring(towns);
        Game g(b, towns, std::array<uint8_t, kPlayerSlots>{2, 1, 0, 0, 0, 0, 0, 0}, 50, seed);
        g.setComputerTownWindow(true);
        for (int i = 0; i < 400 && !g.computerTown().pending && g.isComputer(g.currentPlayer()); ++i)
            if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
        if (!g.computerTown().pending || g.computerTown().actions.empty()) continue;
        CHECK(g.takeOverComputer());
        CHECK(g.computerTown().pending && g.computerTurnRunning());
        CHECK(g.pressComputerTownAction()); // the first purchase or card still acts
        g.closeComputerTown();
        CHECK(!g.computerTurnRunning() && !g.computerAdvance());
        CHECK(g.phase() == Game::Phase::Arrived); // the human ends the stop himself
        found = true;
    }
    CHECK(found);
}

int main() {
    keys();
    equivalence();
    takeover();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("computer-town-test: OK");
    return failures ? 1 : 0;
}
