// SPDX-License-Identifier: GPL-3.0-only
// A computer's card press in the card window (seg3:4161, round computer-card-window): the
// steps of the press, the pending card of Game::setComputerCardWindow and its equivalence
// with the immediate play (same draws, same order, same state).
#include "computer_replay.hpp"
#include "game.hpp"
#include "save.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// A ring of 13 fields ten cells apart, London (kind 6) at 0 and Rom (kind 6) at 12, the
// fields between yellow (kind 3, a card each stop: full hands, discards) or `kind`.
static Board ring(std::vector<Town>& towns, int kind) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = uint16_t(i % 2 ? 3 : kind);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].x = 0; towns[0].name = "London";
    towns[1].x = 120; towns[1].name = "Rom";
    return b;
}

static void steps() {
    ReplayTiming t;
    const auto s = cardPressSteps();
    CHECK(s.size() == 2 && s[0].action == kCardPressFocus && s[1].action == kCardPressSpace);
    CHECK(replayPasses(s[0].wait, t) == 1);  // one pass of seg2:1C37 -> seg5:6D20 (state 9)
    CHECK(replayPasses(s[1].wait, t) == 46); // seg3:41E2: seg6:0F60(1500)
    t.pauseFactor = 3.0;                     // 0F60 has no pause factor
    CHECK(replayMs(s[1].wait, t) == 920);
    t.tempo = 2; // recomp: Computerzüge divides the replay waits (user decision 2026-12-01)
    CHECK(replayMs(s[1].wait, t) == 460 && computerFirstCommandMs(t) == 330);
    t.tempo = 4;
    CHECK(replayMs(s[1].wait, t) == 230);

    ReplayCursor c;
    t = ReplayTiming{};
    c.start(cardPressSteps(), t, 0);
    CHECK(c.take(19) == -1 && c.take(20) == kCardPressFocus);
    CHECK(c.take(939) == -1 && c.take(940) == kCardPressSpace && !c.active());
}

// One turn of the window's stepwise path: computerAdvance, the press whenever a card waits.
static void stepwiseTurn(Game& g, int& plays, int& discards) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard) {
        const Game::ComputerCard card = g.computerCard();
        if (card.slot >= 0) {
            CHECK(g.computerTurnRunning());
            CHECK(!g.computerAdvance()); // waits for the press
            (card.discard ? discards : plays) += 1;
            CHECK(g.pressComputerCard());
            CHECK(g.computerCard().slot < 0);
            if (card.discard) { // the drop is reported with the rest of the stop, as one log
                CHECK(g.messages().empty());
                g.computerAdvance();
                CHECK(!g.messages().empty() && g.messages().front().find(" legt ") != std::string::npos);
            }
        } else if (!g.computerAdvance() && !g.computerTurnRunning() && g.computerCard().slot < 0) {
            g.runComputerTurn(); // nothing more stepwise (e.g. no route): as the plain game
        }
    }
}

static void stepwiseTurnPlain(Game& g) {
    const int serial = g.turnSerial();
    for (int guard = 0; guard < 2000 && g.turnSerial() == serial && g.phase() != Game::Phase::GameOver; ++guard)
        if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
}

static void equivalence() {
    int plays = 0, discards = 0;
    for (int kind : {4, 3}) {
        for (uint16_t seed = 1; seed <= 12; ++seed) {
            std::vector<Town> towns;
            const Board b = ring(towns, kind);
            const std::array<uint8_t, kPlayerSlots> slots{2, 2, 2, 0, 0, 0, 0, 0};
            Game plain(b, towns, slots, 50, seed);
            Game shown(b, towns, slots, 50, seed);
            shown.setComputerCardWindow(true);
            bool same = true;
            for (int turn = 0; turn < 60 && same && plain.phase() != Game::Phase::GameOver; ++turn) {
                stepwiseTurnPlain(plain);
                stepwiseTurn(shown, plays, discards);
                same = SaveCodec::encode(plain) == SaveCodec::encode(shown);
            }
            CHECK(same);
        }
    }
    std::printf("card presses: %d plays, %d discards\n", plays, discards);
    CHECK(plays > 0 && discards > 0);
}

static void takeover() {
    // A pending press survives a takeover (seg3:4161 has no seg2:5C02 test); the window
    // then drops it and passes its Space to the human's card window.
    bool found = false;
    for (uint16_t seed = 1; seed <= 40 && !found; ++seed) {
        std::vector<Town> towns;
        const Board b = ring(towns, 4);
        Game g(b, towns, std::array<uint8_t, kPlayerSlots>{2, 1, 0, 0, 0, 0, 0, 0}, 50, seed);
        g.setComputerCardWindow(true);
        for (int i = 0; i < 400 && g.computerCard().slot < 0; ++i) {
            if (g.isComputer(g.currentPlayer())) { if (!g.computerAdvance()) g.runComputerTurn(); }
            else break; // only the computer's first turn is tried per seed
        }
        if (g.computerCard().slot < 0) continue;
        const Game::ComputerCard card = g.computerCard();
        CHECK(g.takeOverComputer());
        CHECK(g.computerCard().slot == card.slot && g.computerTurnRunning());
        g.dropComputerCard();
        CHECK(g.computerCard().slot < 0 && !g.computerTurnRunning());
        CHECK(!g.pressComputerCard());
        found = true;
    }
    CHECK(found);
}

int main() {
    steps();
    equivalence();
    takeover();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("computer-card-test: OK");
    return failures ? 1 : 0;
}
