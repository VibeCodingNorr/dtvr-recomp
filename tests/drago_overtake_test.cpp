// SPDX-License-Identifier: GPL-3.0-only
// Dr. Drago changes hands at every field the drive reaches by a forward step, not only
// at the last one (seg2:B290 from seg2:1F92 when driving on and seg2:2057 at the stop),
// and a step back runs it on the field being left (seg2:1F5E / 1FA0, DS:9488 = 1).
#include "game.hpp"
#include "save.hpp"

#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static std::string replaceLine(const std::string& save, const std::string& key, const std::string& line) {
    std::istringstream in(save);
    std::string out, l;
    while (std::getline(in, l)) out += (l.rfind(key, 0) == 0 ? line : l) + "\n";
    return out;
}

static std::string findLine(const std::string& save, const std::string& key) {
    std::istringstream in(save);
    std::string l;
    while (std::getline(in, l)) if (l.rfind(key, 0) == 0) return l;
    throw std::runtime_error("line absent: " + key);
}

// A ring of 13 fields, London at 0.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i);
        f.kind = 1;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].name = "London";
    towns[1].x = 12;
    towns[1].name = "Rom";
    return b;
}

// Player 0 to move with an allowance of 5; player 1 stands on field `field1` and
// holds Dr. Drago when `holder1`, else player 0 holds him.
static bool prepare(Game& g, int field1, bool holder1) {
    g.setRandomEvents(false);
    if (g.currentPlayer() != 0 || !g.roll() || g.phase() != Game::Phase::Move) return false;
    std::string save = SaveCodec::encode(g);
    std::istringstream p1(findLine(save, "player 1 ").substr(9));
    int status = 0, flags = 0, field = 0;
    p1 >> status >> flags >> field;
    save = replaceLine(save, "player 1 ", "player 1 " + std::to_string(status) + ' ' + std::to_string(flags) + ' '
                                              + std::to_string(field1));
    save = replaceLine(save, "drago ", std::string("drago ") + (holder1 ? "1" : "0") + " 0 5");
    save = replaceLine(save, "counter ", "counter 5");
    std::string error;
    if (!SaveCodec::decode(g, save, error)) { std::fprintf(stderr, "decode: %s\n", error.c_str()); return false; }
    g.takeNotices();
    return g.phase() == Game::Phase::Move && g.allowance() == 5;
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    int checked = 0;
    for (uint16_t seed = 1; seed < 200 && checked < 3; ++seed) {
        // Overtaking: player 0 drives through field 2, where the holder stands.
        Game g(board, towns, 2, 0, seed);
        if (!prepare(g, 2, true)) continue;
        ++checked;
        CHECK(g.step(Direction::Right) && g.drago().holder == 1);
        CHECK(g.step(Direction::Right) && g.drago().holder == 0); // passing, two steps left
        CHECK(g.step(Direction::Right) && g.drago().holder == 0); // drives on with him
        // A step back leaves field 3 (nobody there), arrives on field 2 without a meeting.
        CHECK(g.step(Direction::Left) && g.drago().holder == 0);
        // The next step back leaves field 2 where player 1 stands: he takes him back.
        CHECK(g.step(Direction::Left) && g.drago().holder == 1);

        // The holder overtakes: Dr. Drago stays with the player he passes.
        Game h(board, towns, 2, 0, seed);
        if (!prepare(h, 1, false)) { CHECK(false); continue; }
        CHECK(h.step(Direction::Right) && h.drago().holder == 1);
        CHECK(h.step(Direction::Right) && h.drago().holder == 1);
    }
    CHECK(checked == 3);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
