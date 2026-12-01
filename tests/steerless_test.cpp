// SPDX-License-Identifier: GPL-3.0-only
// Steuerlos (card 13, seg3:1994) and the status swap of seg2:0A2F / 0CF9 (DS:10): the
// victim plays and spins himself; once the move has started the computer drives it
// with random route scores, and the Return of the arrival gives the status back.
#include "game.hpp"
#include "save.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// A ring of 13 town fields (kind 4) ten cells apart.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = 4;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].x = 0; towns[0].name = "London";
    towns[1].x = 120; towns[1].name = "Rom";
    return b;
}

static int slotOf(const Game& g, int player, int lo, int hi) {
    for (int s = 0; s < 8; ++s) {
        const int t = g.deck().typeOfSlot(g.hand(player)[size_t(s)]);
        if (t >= lo && t <= hi) return s;
    }
    return -1;
}

// Player 0 plays Steuerlos on player 1 and ends his turn; true when player 1 is next.
static bool steerlessOnOne(Game& g) {
    const int slot = slotOf(g, 0, 13, 13);
    if (slot < 0 || !g.playCard(slot, 1)) return false;
    if (g.phase() == Game::Phase::Roll && g.currentPlayer() == 0) g.roll();
    while (g.phase() == Game::Phase::Move) g.step(Direction::Right);
    if (g.phase() == Game::Phase::Arrived && g.arrivalDue()) g.pressReturn();
    return g.phase() == Game::Phase::Arrived && g.endTurn() && g.currentPlayer() == 1
           && g.phase() == Game::Phase::Roll && (g.players()[1].flags & kFlagSteerless);
}

// After seg2:0A2F: status 2, DS:10 the old status, the bit cleared, the computer drives.
static void checkSwapped(const Game& g, int saved) {
    CHECK(g.phase() == Game::Phase::Move && g.currentPlayer() == 1);
    CHECK(!(g.players()[1].flags & kFlagSteerless));
    CHECK(g.steerlessSavedStatus() == saved && g.players()[1].status == 2);
    CHECK(g.isComputer(1) && g.computerControls() && g.computerTurnRunning());
    CHECK(g.portraitStatus(1) == saved); // seg2:2F50: P1 for a human (DS:10 = 1)
    CHECK(g.computerEscapeAction() == Game::EscapeAction::None); // seg1:024A
}

// The computer drives to the end; the Return restores the status (seg2:0CF9).
static void driveToArrival(Game& g, int saved) {
    for (int guard = 0; guard < 100 && g.computerTurnRunning() && g.phase() == Game::Phase::Move; ++guard)
        g.computerAdvance();
    CHECK(g.phase() == Game::Phase::Arrived && g.currentPlayer() == 1);
    CHECK(g.steerlessSavedStatus() == 0 && g.players()[1].status == saved);
    if (saved == 1) {
        // seg5:6D20 acts no more: the human handles his field and ends the turn himself.
        g.computerAdvance();
        CHECK(!g.computerTurnRunning() && !g.isComputer(1) && g.portraitStatus(1) == 1);
        CHECK(g.phase() == Game::Phase::Arrived && g.currentPlayer() == 1);
    }
}

static void humanSpins() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    const std::array<uint8_t, kPlayerSlots> slots{1, 1, 0, 0, 0, 0, 0, 0};
    for (uint16_t seed = 1; seed < 3000; ++seed) {
        Game g(board, towns, slots, 0, seed, 8);
        g.setRandomEvents(false);
        if (!steerlessOnOne(g)) continue;
        // Before the spin the victim is a human (DS:10 = 0): his own card choice and spin.
        CHECK(!g.isComputer(1) && !g.computerControls() && !g.computerTurnRunning());
        CHECK(g.steerlessSavedStatus() == 0 && g.portraitStatus(1) == 1);
        CHECK(g.computerEscapeAction() == Game::EscapeAction::None);
        if (!g.roll() || g.phase() != Game::Phase::Move) continue;
        checkSwapped(g, 1);
        driveToArrival(g, 1);
        return;
    }
    CHECK(false); // no seed with Steuerlos in the first hand
}

static void cardMove() {
    // An "n Felder" card (types 29-34): seg3:3ABA ff. call seg2:0A2F after the timer.
    std::vector<Town> towns;
    const Board board = ring(towns);
    const std::array<uint8_t, kPlayerSlots> slots{1, 1, 0, 0, 0, 0, 0, 0};
    for (uint16_t seed = 1; seed < 6000; ++seed) {
        Game g(board, towns, slots, 0, seed, 8);
        g.setRandomEvents(false);
        g.setTimeLimit(true);
        if (!steerlessOnOne(g)) continue;
        const int slot = slotOf(g, 1, 29, 34);
        if (slot < 0) continue;
        CHECK(g.playCard(slot, -1)); // the victim plays his card himself
        if (g.phase() != Game::Phase::Move) continue;
        CHECK(g.timeLimitRunning()); // seg2:3ABD before seg2:0A2F
        checkSwapped(g, 1);
        driveToArrival(g, 1);
        CHECK(!g.timeLimitRunning()); // the Return kills the timer (seg2:0CEE)
        return;
    }
    CHECK(false); // no seed with Steuerlos and an "n Felder" card
}

static void computerVictim() {
    // A computer under Steuerlos: its own card choice (seg5:7509 reads the bit), then
    // DS:10 = 2 after the spin, and status 2 again at the Return.
    std::vector<Town> towns;
    const Board board = ring(towns);
    const std::array<uint8_t, kPlayerSlots> slots{1, 2, 0, 0, 0, 0, 0, 0};
    for (uint16_t seed = 1; seed < 3000; ++seed) {
        Game g(board, towns, slots, 0, seed, 8);
        g.setRandomEvents(false);
        if (!steerlessOnOne(g)) continue;
        CHECK(g.steerlessSavedStatus() == 0);
        if (!g.computerAdvance() || g.phase() != Game::Phase::Move) continue;
        checkSwapped(g, 2);
        driveToArrival(g, 2);
        return;
    }
    CHECK(false);
}

// A new game or a load replaces the state mid-swap (the demo ended by Escape during a
// Steuerlos drive): DS:10 and the computer's state must not reach the new game
// (seg4:0DBD / 05F6 / 067B, seg5:6CE8), or its first Return would write status 2.
static void replacedMidSwap() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    const std::array<uint8_t, kPlayerSlots> slots{1, 1, 0, 0, 0, 0, 0, 0};
    for (uint16_t seed = 1; seed < 3000; ++seed) {
        Game g(board, towns, slots, 0, seed, 8);
        g.setRandomEvents(false);
        if (!steerlessOnOne(g) || !g.roll() || g.phase() != Game::Phase::Move) continue;
        CHECK(g.steerlessSavedStatus() == 1 && g.computerTurnRunning());
        Game fresh(board, towns, slots, 0, uint16_t(seed + 1), 8);
        std::string error;
        CHECK(SaveCodec::decode(g, SaveCodec::encode(fresh), error));
        CHECK(g.steerlessSavedStatus() == 0 && !g.computerTurnRunning());
        CHECK(g.computerEscapeAction() == Game::EscapeAction::None); // two humans
        CHECK(g.players()[0].status == 1 && g.players()[1].status == 1);
        return;
    }
    CHECK(false); // no seed with Steuerlos in the first hand
}

int main() {
    humanSpins();
    cardMove();
    computerVictim();
    replacedMidSwap();
    if (!failures) std::puts("steerless-test: OK");
    return failures ? 1 : 0;
}
