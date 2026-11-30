// SPDX-License-Identifier: GPL-3.0-only
// Damaged or crafted saves (code review 2026-11-30, F1-F5): indexes, non-finite and huge
// numbers, narrowing and file size are refused with the game unchanged; files are
// written durably (fsync of file and directory) and a failed sync keeps the old file.
#include "rules.hpp"
#include "save.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Ring of 13 fields with London and Rom (as tests/save_test.cpp).
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 3 == 0 ? 4 : i % 3 == 1 ? 3 : 1;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].x = 0; towns[0].name = "London";
    towns[1].x = 120; towns[1].name = "Rom";
    Town t;
    t.x = 30;
    t.name = "Stadt";
    t.entries[0].name = "Haus";
    t.entries[0].value = 10000;
    t.entries[0].words = {4, 1, 0};
    towns.push_back(t);
    return b;
}

// Replaces the whole line that starts with `prefix`.
static std::string withLine(std::string text, const std::string& prefix, const std::string& line) {
    const size_t at = text.find("\n" + prefix);
    if (at == std::string::npos) return {};
    const size_t end = text.find('\n', at + 1);
    return text.replace(at + 1, end - at - 1, line);
}

static std::string insertBeforeEnd(std::string text, const std::string& line) {
    return text.insert(text.rfind("end\n"), line + "\n");
}

static int failingSync(int) {
    errno = EIO;
    return -1;
}

static int countingSyncCalls = 0;
static int countingSync(int fd) {
    ++countingSyncCalls;
    return ::fsync(fd);
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, 2, 1, 7, 2);
    for (int p = 0; p < 3; ++p) g.setComputer(p, true);
    for (int i = 0; i < 6 && g.phase() != Game::Phase::GameOver; ++i) g.runComputerTurn();
    const std::string saved = SaveCodec::encode(g);
    const std::string before = saved;
    std::string error;
    {
        Game copy(board, towns, 1, 0, 1, 1);
        CHECK(SaveCodec::decode(copy, saved, error)); // the unchanged save loads
    }
    auto rejects = [&](const std::string& text) {
        std::string why;
        const bool ok = !text.empty() && !SaveCodec::decode(g, text, why) && !why.empty() && SaveCodec::encode(g) == before;
        if (!ok) std::fprintf(stderr, "  accepted or changed: %s\n", why.c_str());
        return ok;
    };
    auto accepts = [&](const std::string& text) {
        Game copy(board, towns, 1, 0, 1, 1);
        std::string why;
        const bool ok = !text.empty() && SaveCodec::decode(copy, text, why);
        if (!ok) std::fprintf(stderr, "  refused: %s\n", why.c_str());
        return ok;
    };

    // F1: a player in play without a field (fuzz/crafted_field.txt: `player 1 2 0 -1`).
    CHECK(rejects(withLine(saved, "player 1 ", "player 1 2 0 -1")));
    CHECK(rejects(withLine(saved, "player 1 ", "player 1 1 0 13")));   // beyond the board
    CHECK(accepts(withLine(saved, "player 7 ", "player 7 0 0 -1")));   // a free slot may have none
    // Owners and landlords: a player slot or 0xFF (free).
    auto townLine = [](int whole, int owner, int landlord) {
        std::string line = "town 2 " + std::to_string(whole) + " " + std::to_string(owner) + " 0x0p+0 "
                           + std::to_string(landlord) + (landlord == 255 ? " 0" : " 12");
        for (size_t e = 1; e < TownState{}.entries.size(); ++e) line += " 255 0x0p+0 255 0";
        return line;
    };
    CHECK(rejects(withLine(saved, "town 2 ", townLine(255, 9, 255))));  // owner beyond the players
    CHECK(rejects(withLine(saved, "town 2 ", townLine(255, 1, 200))));  // landlord
    CHECK(rejects(withLine(saved, "town 2 ", townLine(8, 255, 255))));  // whole-town owner
    CHECK(accepts(withLine(saved, "town 2 ", townLine(255, 1, 0))));
    // Obstacles: known types, cells on the 256 x 256 map, investments with an investor.
    CHECK(accepts(insertBeforeEnd(saved, "obstacle 29 16 3 10 0 0 2 -1 0x0p+0")));
    CHECK(rejects(insertBeforeEnd(saved, "obstacle 29 3 3 10 0 0 2 -1 0x0p+0")));       // no such type
    CHECK(rejects(insertBeforeEnd(saved, "obstacle 29 16 3 256 0 0 2 -1 0x0p+0")));     // off the map
    CHECK(rejects(insertBeforeEnd(saved, "obstacle 29 1024 3 0 0 -1 0 -1 0x1.388p+13"))); // investment, no player
    CHECK(accepts(insertBeforeEnd(saved, "obstacle 29 1024 3 0 0 -1 0 1 0x1.388p+13")));

    // F2: only finite, bounded doubles.
    for (const char* v : {"nan", "inf", "-inf", "1e300", "0", "-1", "2e6"})
        CHECK(rejects(withLine(saved, "calendar ", std::string("calendar 10 0 ") + v)));
    CHECK(accepts(withLine(saved, "calendar ", "calendar 10 0 0x1.2p+0")));
    for (const char* v : {"nan", "inf", "1e300", "-1e16"})
        CHECK(rejects(withLine(saved, "money 1 ", std::string("money 1 ") + v + " 0x0p+0 0x0p+0 0x0p+0")));
    CHECK(accepts(withLine(saved, "money 1 ", "money 1 -1e14 0x0p+0 0x0p+0 0x0p+0")));
    // _ftol (seg10:368A): chop, low 32 bits; fistp's integer indefinite gives 0.
    CHECK(ftol(-1.9) == -1 && ftol(1.9) == 1 && ftol(4294967301.0) == 5 && ftol(2147483648.0) == INT32_MIN);
    CHECK(ftol(std::nan("")) == 0 && ftol(HUGE_VAL) == 0 && ftol(-HUGE_VAL) == 0 && ftol(1e300) == 0);
    CHECK(ftol(0x1p63) == 0 && ftol(-0x1p63) == 0 && ftol(0x1p40 + 7.0) == 7);

    // F5: integers that do not fit their field are refused, not narrowed.
    CHECK(rejects(withLine(saved, "events ", "events 2147483648 5 0")));
    CHECK(accepts(withLine(saved, "events ", "events 2147483647 5 0")));
    CHECK(rejects(withLine(saved, "rng ", "rng 4294967296")));

    // F3 and F4: files.
    const fs::path dir = fs::temp_directory_path() / ("dtvr-save-hardening-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string file = (dir / "slot1.sav").string();
    countingSyncCalls = 0;
    CHECK(writeFileAtomic(file, saved, error, countingSync) && countingSyncCalls == 2); // file, then directory
    std::string text;
    CHECK(readSaveFile(file, text, error) && text == saved);
    // A failed sync is a failed save: the temporary file is gone, the old file intact.
    CHECK(!writeFileAtomic(file, "anders", error, failingSync) && !error.empty());
    CHECK(readSaveFile(file, text, error) && text == saved && !fs::exists(file + ".tmp"));
    CHECK(!syncDirectory((dir / "missing").string(), error, countingSync));
    // A read-only directory: nothing is written, the old file stays.
    if (::geteuid() != 0) {
        ::chmod(dir.c_str(), 0500);
        CHECK(!writeSaveFile(file, "anders", error) && error.find(".tmp") != std::string::npos);
        ::chmod(dir.c_str(), 0700);
        CHECK(readSaveFile(file, text, error) && text == saved);
    }
    // F3: files above 1 MB are not read.
    {
        std::ofstream big(dir / "big.sav", std::ios::binary);
        big << std::string((1 << 20) + 1, 'x');
    }
    CHECK(!readSaveFile((dir / "big.sav").string(), text, error) && error.find("zu gross") != std::string::npos);
    {
        std::ofstream edge(dir / "edge.sav", std::ios::binary);
        edge << std::string(1 << 20, 'x');
    }
    CHECK(readSaveFile((dir / "edge.sav").string(), text, error) && text.size() == size_t(1) << 20);
    fs::remove_all(dir);

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("save_hardening_test: OK");
    return failures != 0;
}
