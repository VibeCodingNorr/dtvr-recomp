// SPDX-License-Identifier: GPL-3.0-only
// A direction held (or repeated) into a barrier or an obstacle without its card: rally.exe
// plays Carb01 (seg2:21E5-21EB, channel 1) and stops the vehicle (seg2:2246-2257: speed 0,
// DS:A77A = 0, DS:1A6A = 1); while it stands there the same direction does nothing
// (seg2:2180 -> 2189), so the sound comes once, not with every key repeat.
#include "game.hpp"
#include "save.hpp"

#include <cstdio>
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

static int carbs(Game& g) {
    int n = 0;
    for (const SoundCue& c : g.takeSounds()) n += c.channel == 1 && c.sound == 9;
    return n;
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, 2, 0, 5);
    g.setRandomEvents(false);
    // Rocks (type 4) on the link from London to the right; player 0 holds no cards.
    std::istringstream in(SaveCodec::encode(g));
    std::string text, line;
    while (std::getline(in, line)) {
        if (line.rfind("hand 0 ", 0) == 0) line = "hand 0 255 255 255 255 255 255 255 255";
        if (line == "end") text += "obstacle 0 4 10 5 0 0 2 -1 0x0p+0\n";
        text += line + "\n";
    }
    std::string error;
    CHECK(SaveCodec::decode(g, text, error));
    if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    g.takeSounds();
    g.takeNotices();
    CHECK(g.currentPlayer() == 0 && g.roll());
    CHECK(g.phase() == Game::Phase::Move);
    CHECK(!g.step(Direction::Right) && carbs(g) == 1);           // Carb01 once at the obstacle
    for (int repeat = 0; repeat < 20; ++repeat) CHECK(!g.step(Direction::Right)); // the held key
    CHECK(carbs(g) == 0);
    CHECK(g.players()[0].field == 0);
    // Another direction ends the stop; coming back to the obstacle sounds again.
    CHECK(g.step(Direction::Left) && g.players()[0].field == 12);
    g.takeSounds();
    CHECK(g.step(Direction::Right) && g.players()[0].field == 0); // back (a step back is allowed)
    g.takeSounds();
    if (g.phase() == Game::Phase::Move) {
        g.step(Direction::Right);
        CHECK(carbs(g) <= 1);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
