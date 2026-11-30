// SPDX-License-Identifier: GPL-3.0-only
// "Spiel fortsetzen" loads the newest save of the running edition (recomp, user decision
// 2026-11-26): the autosave or any slot by file time; ties, absent, malformed and foreign
// files, and the other edition's directory (docs/save-format.md "Continue").
#include "save.hpp"
#include "save_slots.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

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

// Sets a file's time to `base` plus `seconds`.
static void stamp(const fs::path& file, fs::file_time_type base, int seconds) {
    fs::last_write_time(file, base + std::chrono::seconds(seconds));
}

static int newest(const SaveSlots& slots) {
    const auto c = slots.continueCandidates();
    return c.empty() ? -2 : c.front().slot;
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game german(board, towns, 1, 0, 3, 1);
    Game english(board, towns, 1, 0, 4, 1);
    english.setEdition(Edition::EnglishRetail);
    std::string error;

    const fs::path base = fs::temp_directory_path() / "dtvr-recomp-save-continue-test";
    fs::remove_all(base);
    const fs::path deDir = base / "saves", enDir = base / "saves-en-us-retail";
    const SaveSlots de(deDir, Edition::GermanRetail), en(enDir, Edition::EnglishRetail);
    const auto t0 = fs::file_time_type::clock::now() - std::chrono::hours(1);

    // Nothing saved (the directory does not even exist): Continue is grayed and fails.
    CHECK(!de.hasContinue() && de.continueCandidates().empty());
    {
        Game g(board, towns, 1, 0, 3, 1);
        int loaded = 7;
        CHECK(!de.loadNewest(g, error, &loaded) && !error.empty() && loaded == 7);
    }

    // The autosave alone; then a slot written later wins over it, and a newer autosave again.
    CHECK(de.saveAuto(german, error));
    stamp(de.autoFile(), t0, 10);
    CHECK(de.hasContinue() && newest(de) == -1);
    CHECK(de.save(4, german, "Mai (1) - Anna", error));
    stamp(de.file(4), t0, 20);
    CHECK(newest(de) == 4);
    stamp(de.autoFile(), t0, 30);
    CHECK(newest(de) == -1);
    // A slot newer than the autosave is the one loaded.
    CHECK(de.save(2, german, "Maerz (1) - Anna", error));
    stamp(de.file(2), t0, 40);
    {
        Game g(board, towns, 1, 0, 9, 1);
        int loaded = -5;
        CHECK(de.loadNewest(g, error, &loaded) && loaded == 2 && error.empty());
        const auto order = de.continueCandidates();
        CHECK(order.size() == 3 && order[0].slot == 2 && order[1].slot == -1 && order[2].slot == 4);
    }

    // Equal times: the autosave first, then the lower slot.
    stamp(de.autoFile(), t0, 50);
    stamp(de.file(2), t0, 50);
    stamp(de.file(4), t0, 50);
    {
        const auto order = de.continueCandidates();
        CHECK(order.size() == 3 && order[0].slot == -1 && order[1].slot == 2 && order[2].slot == 4);
    }
    stamp(de.autoFile(), t0, 45);
    {
        const auto order = de.continueCandidates();
        CHECK(order.size() == 3 && order[0].slot == 2 && order[1].slot == 4 && order[2].slot == -1);
    }

    // Another edition's save in this directory is never a candidate, however new.
    CHECK(de.save(6, english, "January (1) - Bob", error));
    stamp(de.file(6), t0, 100);
    CHECK(newest(de) == 2);
    // A newer save in the other edition's own directory does not count either.
    CHECK(en.save(0, english, "January (1) - Bob", error));
    stamp(en.file(0), t0, 200);
    CHECK(newest(de) == 2 && newest(en) == 0 && en.continueCandidates().size() == 1);

    // A file with a malformed header is left out; one with a good header but a broken
    // body is skipped when loading, with its reason, for the next newest.
    {
        std::ofstream(de.file(7)) << "kein Spielstand\n";
        stamp(de.file(7), t0, 300);
        CHECK(newest(de) == 2);
        std::ofstream(de.file(8)) << "DTVR-RECOMP-SAVE " << kSaveFormat << "\nedition de-retail\nrules 1\nend\n";
        stamp(de.file(8), t0, 400);
        CHECK(newest(de) == 8);
        Game g(board, towns, 1, 0, 9, 1);
        int loaded = -5;
        CHECK(de.loadNewest(g, error, &loaded) && loaded == 2 && !error.empty());
    }

    // Only broken candidates: loading fails with the reasons, the running game is unchanged.
    {
        const fs::path brokenDir = base / "broken";
        const SaveSlots broken(brokenDir, Edition::GermanRetail);
        fs::create_directories(brokenDir);
        std::ofstream(broken.autoFile()) << "DTVR-RECOMP-SAVE " << kSaveFormat << "\nedition de-retail\nend\n";
        CHECK(broken.hasContinue());
        Game g(board, towns, 1, 0, 9, 1);
        const std::string before = SaveCodec::encode(g);
        CHECK(!broken.loadNewest(g, error) && !error.empty() && SaveCodec::encode(g) == before);
    }

    // A removed newest file: the next newest follows.
    fs::remove(de.file(8));
    fs::remove(de.file(2));
    CHECK(newest(de) == 4);

    // The one-time copy into an edition's own directory keeps the files' times.
    {
        const fs::path shared = base / "shared", own = base / "own-en";
        const SaveSlots common(shared, Edition::GermanRetail);
        CHECK(common.save(1, english, "January (1) - Bob", error) && common.saveAuto(english, error));
        stamp(common.file(1), t0, 500);
        stamp(common.autoFile(), t0, 400);
        EditionAdoption adoption;
        CHECK(adoptEditionSaves(shared, own, Edition::EnglishRetail, adoption) && adoption.copied == 2);
        const SaveSlots mine(own, Edition::EnglishRetail);
        CHECK(newest(mine) == 1);
        CHECK(fs::last_write_time(mine.file(1)) == fs::last_write_time(common.file(1)));
    }

    fs::remove_all(base);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
