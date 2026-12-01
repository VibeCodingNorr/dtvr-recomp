// SPDX-License-Identifier: GPL-3.0-only
// In front of a barrier or an obstacle without its card: rally.exe counts the step at the
// departure (seg2:1EA3), plays Carb01 once (seg2:21E5-21EB, channel 1) and stops the
// vehicle on the road (seg2:2246-2257: speed 0, DS:A77A = 0, DS:1A6A = 1). While it
// stands there only the reversing key does something (seg2:2180 -> 2189-2196, table
// DS:19E4): it clears DS:1A6A (219A) and drives back with the counter's back step (22E1 ->
// seg2:3620), so the step is given back; the same key and the others do nothing (21CD).
#include "game.hpp"
#include "save.hpp"
#include "save_slots.hpp"

#include <cstdio>
#include <filesystem>
#include <sstream>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = 1;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].name = "London";
    towns[1].x = 120;
    towns[1].name = "Rom";
    return b;
}

static int count(Game& g, int sound) {
    int n = 0;
    for (const SoundCue& c : g.takeSounds()) n += c.channel == 1 && c.sound == sound;
    return n;
}

// Rocks (type 4) at cell (5, 0) on the link from London to the right; player 0 holds no
// card, player 1 (status `other`) none either.
static Game prepared(const Board& board, const std::vector<Town>& towns, int status0) {
    Game g(board, towns, 2, 0, 5);
    g.setRandomEvents(false);
    std::istringstream in(SaveCodec::encode(g));
    std::string text, line;
    while (std::getline(in, line)) {
        if (line.rfind("hand 0 ", 0) == 0) line = "hand 0 255 255 255 255 255 255 255 255";
        if (line.rfind("player 0 ", 0) == 0) line = "player 0 " + std::to_string(status0) + line.substr(10);
        if (line == "end") text += "obstacle 0 4 10 5 0 0 2 -1 0x0p+0\n";
        text += line + "\n";
    }
    std::string error;
    CHECK(SaveCodec::decode(g, text, error));
    if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    g.takeSounds();
    g.takeNotices();
    return g;
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    {
        Game g = prepared(board, towns, 1);
        CHECK(g.currentPlayer() == 0 && g.roll() && g.phase() == Game::Phase::Move);
        const int taken = g.stepsTaken();
        CHECK(!g.step(Direction::Right) && count(g, 9) == 1);            // Carb01 once
        CHECK(g.stoppedAtBarrier() && g.players()[0].field == 0);
        CHECK(g.barrierStopCell().x == 4 && g.barrierStopCell().y == 0); // the cell before the rocks
        CHECK(g.stepsTaken() == taken + 1);                              // counted at the departure
        for (int repeat = 0; repeat < 20; ++repeat) CHECK(!g.step(Direction::Right)); // held / repeated
        CHECK(!g.step(Direction::Up) && !g.step(Direction::Down));       // other keys do nothing
        CHECK(g.takeSounds().empty() && g.stoppedAtBarrier());
        // Saving is refused while the vehicle stands on the road.
        {
            const auto dir = std::filesystem::temp_directory_path() / "dtvr-held-key-test";
            std::filesystem::remove_all(dir);
            std::string error;
            CHECK(!SaveSlots(dir).save(0, g, "x", error) && !error.empty());
            std::filesystem::remove_all(dir);
        }
        // The reversing key drives back to the field and gives the step back.
        CHECK(g.step(Direction::Left) && !g.stoppedAtBarrier() && g.players()[0].field == 0);
        CHECK(g.stepsTaken() == taken && count(g, 0) == 1); // Plopp01 back on the field
        // Driving there again meets the rocks again.
        CHECK(!g.step(Direction::Right) && count(g, 9) == 1 && g.stoppedAtBarrier());
        CHECK(g.step(Direction::Left) && g.step(Direction::Left) && g.players()[0].field == 12);
    }
    // The stopped step is the last of the allowance: no arrival from the road cell.
    // seg2:0D38 compares DS:9592 (the field at the vehicle's cell, seg2:1DAC from
    // seg2:4C7D, -1 off fields) with 0xFFFF and leaves for seg2:1625 (view points only).
    {
        Game g = prepared(board, towns, 1);
        CHECK(g.currentPlayer() == 0 && g.roll() && g.phase() == Game::Phase::Move);
        std::istringstream in(SaveCodec::encode(g));
        std::string text, line;
        while (std::getline(in, line)) text += (line.rfind("counter ", 0) == 0 ? std::string("counter 1") : line) + "\n";
        std::string error;
        CHECK(SaveCodec::decode(g, text, error) && g.phase() == Game::Phase::Move);
        g.takeSounds();
        CHECK(!g.step(Direction::Right) && g.stoppedAtBarrier() && g.stepsTaken() == 1);
        CHECK(!g.arrivalDue() && g.moveComplete()); // the cross still shows M1 (seg4:1305)
        CHECK(!g.pressReturn(true) && g.phase() == Game::Phase::Move && g.stoppedAtBarrier());
        CHECK(g.step(Direction::Left) && g.players()[0].field == 0 && g.stepsTaken() == 0);
        CHECK(!g.arrivalDue()); // back on the field with no step taken: nothing to arrive at
    }
    // A computer never stands at a closed barrier: its route (seg5:72C2) loses masked links
    // (seg5:8B1B) and obstacles without their card (seg5:8453); Game::stopAtBarrier's guard.
    {
        Game g = prepared(board, towns, 2);
        if (g.currentPlayer() == 0 && g.roll() && g.phase() == Game::Phase::Move) {
            g.step(Direction::Right);
            CHECK(!g.stoppedAtBarrier());
        }
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
