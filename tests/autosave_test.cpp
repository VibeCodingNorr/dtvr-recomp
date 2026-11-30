// SPDX-License-Identifier: GPL-3.0-only
// When the game window writes the autosave (autosaveDue, src/save_slots.hpp): only at a
// player change of a game the user started or loaded, as seg8:A870 is called only from
// nextPlayer (seg2:0837). The start-up game behind the intro and the title never writes
// it, so "Spiel fortsetzen" still finds the user's own newest save.
#include "save.hpp"
#include "save_slots.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(4);
    for (int i = 0; i < 4; ++i) {
        b.fields[size_t(i)].x = uint8_t(i * 10);
        b.fields[size_t(i)].kind = i == 0 ? 6 : 1;
        b.fields[size_t(i)].next = {Field::kNone, int16_t((i + 1) % 4), Field::kNone, int16_t((i + 3) % 4)};
    }
    towns.resize(1);
    towns[0].name = "London";
    return b;
}

// The window's per-frame check (src/game_window_frame.cpp) for `game`.
static AutosaveState state(const Game& game, bool running, int lastTurn) {
    return {running, game.demo(), game.humansLeft(), game.computerTurnRunning(), false, game.turnSerial(), lastTurn};
}

int main() {
    // The rule itself.
    AutosaveState s{true, false, true, false, false, 5, 4};
    CHECK(autosaveDue(s));                                  // a player change of a running game
    s.gameRunning = false;
    CHECK(!autosaveDue(s));                                 // intro, title, menu-only start
    s.gameRunning = true;
    s.demo = true;
    CHECK(!autosaveDue(s));
    s.demo = false;
    s.humansLeft = false;
    CHECK(!autosaveDue(s));                                 // only computers (seg2:5C5A)
    s.humansLeft = true;
    s.computerTurnRunning = true;
    CHECK(!autosaveDue(s));
    s.computerTurnRunning = false;
    s.waiting = true;
    CHECK(!autosaveDue(s));                                 // balance, STAT or offer first
    s.waiting = false;
    s.lastTurn = 5;
    CHECK(!autosaveDue(s));                                 // this turn is saved already / the start turn

    // Start-up and Continue: the user's slot 3 was the last save of the previous session.
    std::vector<Town> towns;
    const Board board = ring(towns);
    const fs::path dir = fs::temp_directory_path() / ("dtvr-autosave-test-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    const SaveSlots slots(dir, Edition::GermanRetail);
    std::string error;
    Game played(board, towns, 2, 0, 21, 1);
    played.setComputer(1, true);
    for (int i = 0; i < 4; ++i) played.runComputerTurn();
    CHECK(slots.save(3, played, "Mai (1) - Anna", error));
    fs::last_write_time(slots.file(3), fs::file_time_type::clock::now() - std::chrono::minutes(3));

    // The new session's start-up game (behind the intro and then the title): many frames
    // and turn changes, never an autosave.
    Game startup(board, towns, 2, 0, 99, 1);
    const int startTurn = startup.turnSerial();
    for (int frame = 0; frame < 50; ++frame) {
        if (autosaveDue(state(startup, false, startTurn)) && !slots.saveAuto(startup, error)) break;
        if (frame == 20) startup.runComputerTurn(); // whatever it does, it is not the user's game
    }
    CHECK(!fs::exists(slots.autoFile()));
    // Continue then loads slot 3, the user's newest real save.
    int loaded = -5;
    CHECK(slots.loadNewest(startup, error, &loaded) && loaded == 3);
    CHECK(startup.players()[0].field == played.players()[0].field && startup.players()[1].field == played.players()[1].field);

    // The loaded game runs: its first turn is not autosaved (seg4:0630 -> seg2:0407 has no
    // seg8:A870); the window sets lastTurn to the turn serial at the load.
    CHECK(!autosaveDue(state(startup, true, startup.turnSerial())));
    fs::remove_all(dir);

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("autosave_test: OK");
    return failures != 0;
}
