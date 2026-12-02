// SPDX-License-Identifier: GPL-3.0-only
// Save format: exact round trip, identical continuation, rejected input.
#include "save.hpp"
#include "save_slots.hpp"
#include "settings.hpp"

#include <cstdio>
#include <fstream>
#include <filesystem>
#include <map>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Ring of 13 fields: London and Rom (kind 6), towns with one property, yellow and blue fields.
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
    for (int i = 3; i < 12; i += 3) {
        Town t;
        t.x = uint16_t(i * 10);
        t.name = "Stadt";
        t.entries[0].name = "Haus";
        t.entries[0].value = 10000;
        t.entries[0].words = {4, 1, 0};
        towns.push_back(t);
    }
    return b;
}

static void playTurns(Game& g, int turns) {
    for (int i = 0; i < turns && g.phase() != Game::Phase::GameOver; ++i) g.runComputerTurn();
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);

    Game a(board, towns, 3, 2, 11, 3);
    for (int p = 0; p < 3; ++p) a.setComputer(p, true);
    playTurns(a, 25);
    const std::string saved = SaveCodec::encode(a);
    CHECK(saved.rfind("DTVR-RECOMP-SAVE 10\nedition de-retail\n", 0) == 0 && saved.find("\nend\n") != std::string::npos);

    // Load into a game started differently: the state, and every later turn, match.
    Game b(board, towns, 1, 0, 999, 1);
    std::string error;
    CHECK(SaveCodec::decode(b, saved, error));
    CHECK(SaveCodec::encode(b) == saved);
    playTurns(a, 40);
    playTurns(b, 40);
    CHECK(SaveCodec::encode(a) == SaveCodec::encode(b));
    CHECK(a.phase() == b.phase() && a.currentPlayer() == b.currentPlayer() && a.cash(0) == b.cash(0));

    // A save in the middle of a move keeps the steps (undo still works).
    Game m(board, towns, 2, 1, 5, 1);
    CHECK(m.roll());
    CHECK(m.step(Direction::Right));
    const std::string moving = SaveCodec::encode(m);
    Game n(board, towns, 1, 0, 1, 1);
    CHECK(SaveCodec::decode(n, moving, error) && n.stepsTaken() == 1 && n.phase() == Game::Phase::Move);
    CHECK(n.step(Direction::Left) && n.stepsTaken() == 0);

    // An older format: the header, no colorcycle record (format 9) and no edition record
    // (format 8, round E2).
    auto older = [](std::string text, int format) {
        const size_t c = text.find("\ncolorcycle ");
        if (c != std::string::npos) text.erase(c, text.find('\n', c + 1) - c);
        const size_t e = text.find("\nedition ");
        if (e != std::string::npos) text.erase(e, text.find('\n', e + 1) - e);
        return text.replace(0, text.find('\n'), "DTVR-RECOMP-SAVE " + std::to_string(format));
    };
    // Formats before 7 have no flow records (round R1), before 6 no worth records (round 149).
    auto stripFlow = [](std::string text) {
        for (size_t w; (w = text.find("\nflow ")) != std::string::npos;) text.erase(w, text.find('\n', w + 1) - w);
        return text;
    };
    auto stripWorth = [&](std::string text) {
        for (size_t w; (w = text.find("\nworth ")) != std::string::npos;) text.erase(w, text.find('\n', w + 1) - w);
        return stripFlow(text);
    };
    CHECK(saved.find("\nflow 0 ") != std::string::npos);
    { // format 6: +0x4A and +0x62 start at 0; format 7 needs the flow records
        std::string v6 = stripFlow(saved);
        Game c(board, towns, 1, 0, 3, 1);
        CHECK(!SaveCodec::decode(c, v6, error));
        v6 = older(v6, 6);
        CHECK(SaveCodec::decode(c, v6, error) && c.economy().money(0).monthFlow == 0 && c.economy().money(0).yearFlow == 0);
        CHECK(stripFlow(SaveCodec::encode(c)) == stripFlow(saved));
        std::string bad = saved; // a flow line of a slot that does not exist
        bad.insert(bad.find("\nflow 0 ") + 1, "flow 9 0x0p+0 0\n");
        CHECK(!SaveCodec::decode(c, bad, error));
    }
    CHECK(saved.find("\nworth 0 ") != std::string::npos);
    // Format 1 (round 18, no Risiko record) still loads.
    {
        std::string v1 = stripWorth(saved);
        v1 = older(v1, 1);
        const size_t r = v1.find("\nrisiko ");
        v1.erase(r, v1.find('\n', r + 1) - r);
        const size_t d = v1.find("\ndemo ");
        v1.erase(d, v1.find('\n', d + 1) - d);
        Game c(board, towns, 1, 0, 3, 1);
        CHECK(SaveCodec::decode(c, v1, error) && stripWorth(SaveCodec::encode(c)) == stripWorth(saved));
    }

    // Format 3 (round 26, no stages record): the total is taken from the stages left.
    {
        Game staged(board, towns, 1, 5, 3, 1);
        std::string v3 = stripWorth(SaveCodec::encode(staged));
        CHECK(v3.find("\nstages 5\n") != std::string::npos);
        v3 = older(v3, 3);
        const size_t st = v3.find("\nstages ");
        v3.erase(st, v3.find('\n', st + 1) - st);
        Game c(board, towns, 1, 9, 4, 1);
        CHECK(SaveCodec::decode(c, v3, error) && c.totalStages() == c.remainingStages());
        std::string missing = SaveCodec::encode(staged);
        const size_t ms = missing.find("\nstages ");
        missing.erase(ms, missing.find('\n', ms + 1) - ms);
        CHECK(!SaveCodec::decode(c, missing, error)); // format 4 needs it
    }

    // Format 5 (round 98): the recomp extension record; format 4 saves load with it off.
    {
        Game ext(board, towns, 1, 2, 5, 1);
        ext.setComputerExtraCards(true);
        const std::string v5 = SaveCodec::encode(ext);
        CHECK(v5.find("\nextensions 1\n") != std::string::npos);
        Game d(board, towns, 1, 0, 6, 1);
        CHECK(SaveCodec::decode(d, v5, error) && d.computerExtraCards());
        std::string v4 = stripWorth(v5);
        v4 = older(v4, 4);
        const size_t es = v4.find("\nextensions ");
        v4.erase(es, v4.find('\n', es + 1) - es);
        CHECK(SaveCodec::decode(d, v4, error) && !d.computerExtraCards());
        // Saves of the project's former name (DTVR Recomb) still load; other magics do not.
        std::string legacy = v5;
        legacy.replace(0, 16, "DTVR-RECOMB-SAVE");
        CHECK(SaveCodec::decode(d, legacy, error) && d.computerExtraCards());
        legacy.replace(0, 16, "DTVR-RECOMX-SAVE");
        CHECK(!SaveCodec::decode(d, legacy, error));
        std::string missing = v5;
        const size_t ms = missing.find("\nextensions ");
        missing.erase(ms, missing.find('\n', ms + 1) - ms);
        CHECK(!SaveCodec::decode(d, missing, error)); // format 5 needs it
        CHECK(!SaveCodec::decode(d, stripWorth(v5), error)); // format 6 needs the worth records
        std::string v5only = stripWorth(v5);
        v5only = older(v5only, 5);
        CHECK(SaveCodec::decode(d, v5only, error) && d.economy().money(0).yearRent == 0);
    }

    // Format 8 (round E2): the edition of the data. A save of another edition is refused
    // with a German message, before its data fingerprint; formats before 8 are German.
    {
        Game english(board, towns, 1, 0, 7, 1);
        english.setEdition(Edition::EnglishRetail);
        const std::string en = SaveCodec::encode(english);
        CHECK(en.rfind("DTVR-RECOMP-SAVE 10\nedition en-us-retail\n", 0) == 0);
        Game german(board, towns, 1, 0, 8, 1);
        const std::string de = SaveCodec::encode(german);
        CHECK(!SaveCodec::decode(german, en, error) && error.find("anderen Ausgabe") != std::string::npos
              && error.find("Madcap") != std::string::npos);
        CHECK(SaveCodec::encode(german) == de); // unchanged
        CHECK(!SaveCodec::decode(english, de, error) && error.find("anderen Ausgabe") != std::string::npos);
        CHECK(!SaveCodec::decode(english, older(de, 7), error) && error.find("verrückte") != std::string::npos);
        CHECK(SaveCodec::decode(german, older(de, 7), error));
        Game other(board, towns, 1, 0, 9, 1);
        other.setEdition(Edition::EnglishRetail);
        CHECK(SaveCodec::decode(other, en, error) && other.edition() == Edition::EnglishRetail);
        CHECK(SaveCodec::decode(german, de, error) && german.edition() == Edition::GermanRetail);
        std::string unknown = de;
        unknown.replace(unknown.find("de-retail"), 9, "fr-retail");
        CHECK(!SaveCodec::decode(german, unknown, error) && error.find("unbekannt: fr-retail") != std::string::npos);
        std::string twice = de;
        twice.insert(twice.find("\nrules ") + 1, "edition de-retail\n");
        CHECK(!SaveCodec::decode(german, twice, error));
        std::string none = de;
        none.erase(none.find("\nedition "), 18);
        CHECK(!SaveCodec::decode(german, none, error)); // format 8 needs it
        CHECK(!SaveCodec::decode(german, older(de, 7).insert(19, "edition de-retail\n"), error));
    }

    // A new game is handed over by the codec (PlayView::newGame), so nothing of the map
    // state carries over: the East opened in one game is closed in the next (user
    // decision round E2: europe.map afresh for every new or loaded game, R seg5:182F).
    {
        Game played(board, towns, 1, 0, 12, 1);
        std::string text = SaveCodec::encode(played);
        const size_t st = text.find("\nstate ") + 7;
        size_t field = st;
        for (int i = 0; i < 5; ++i) field = text.find(' ', field) + 1;
        CHECK(text[field] == '0');
        text[field] = '1';
        CHECK(SaveCodec::decode(played, text, error) && played.eastOpen());
        Game fresh(board, towns, 1, 0, 13, 1);
        CHECK(SaveCodec::decode(played, SaveCodec::encode(fresh), error) && !played.eastOpen());
    }

    // Rejected input leaves the game unchanged.
    const std::string before = SaveCodec::encode(b);
    auto rejects = [&](const std::string& text) {
        std::string why;
        const bool ok = SaveCodec::decode(b, text, why);
        return !ok && !why.empty() && SaveCodec::encode(b) == before;
    };
    CHECK(rejects(""));
    CHECK(rejects("SOMETHING ELSE 1\n"));
    CHECK(rejects("DTVR-RECOMP-SAVE 4\nend\n"));
    CHECK(rejects(saved.substr(0, saved.size() / 2)));          // truncated
    std::string bad = saved;
    bad.replace(bad.find("rng "), 4, "rnx ");
    CHECK(rejects(bad));                                         // unknown key
    bad = saved;
    const size_t deck = bad.find("\ndeck ");
    bad.insert(bad.find('\n', deck + 1), " 7");
    CHECK(rejects(bad));                                         // extra value
    bad = saved;
    const size_t turn = bad.find("\nturn ") + 6;
    bad.replace(turn, 1, "9");
    CHECK(rejects(bad));                                         // phase out of range
    std::vector<Town> otherTowns = towns;
    otherTowns[2].entries[0].value = 20000;
    Game other(board, otherTowns, 1, 0, 1, 1);
    std::string why;
    CHECK(!SaveCodec::decode(other, saved, why) && why.find("Originaldaten") != std::string::npos);

    // Files are written atomically and read back unchanged.
    const auto dir = std::filesystem::temp_directory_path() / "dtvr-recomp-save-test";
    std::filesystem::create_directories(dir);
    const std::string path = (dir / "test.sav").string();
    std::string text;
    CHECK(writeSaveFile(path, saved, error) && readSaveFile(path, text, error) && text == saved);
    CHECK(!std::filesystem::exists(path + ".tmp"));
    CHECK(!readSaveFile((dir / "missing.sav").string(), text, error));

    // Save slots (round 33): description as seg8:B413, slot files and the index.
    const std::map<int, std::string> texts{{301, "Januar"}, {302, "Februar"}};
    const std::string description = saveDescription(a, texts);
    CHECK(description.find(" (") != std::string::npos && description.find(a.playerName(0)) != std::string::npos);
    const SaveSlots slots(dir / "slots");
    CHECK(slots.description(3).empty());
    CHECK(slots.save(3, a, description, error) && slots.description(3) == description);
    CHECK(slots.save(5, b, "zweiter\nStand", error) && slots.description(5) == "zweiter Stand");
    CHECK(slots.description(3) == description && slots.description(4).empty());
    // Loading keeps the running random generator (rally.exe saves no seed, round 130) and
    // then does what rally.exe's loader does (Game::resumeLoaded, rules revision 49;
    // tests/load_test.cpp checks its steps): the same as a Session decode plus resumeLoaded.
    auto rngLine = [](const std::string& s) {
        const size_t at = s.find("\nrng ");
        return s.substr(at, s.find('\n', at + 1) - at);
    };
    Game c(board, towns, 1, 0, 7, 1), expect(board, towns, 1, 0, 7, 1);
    CHECK(rngLine(SaveCodec::encode(c)) != rngLine(SaveCodec::encode(a)));
    CHECK(SaveCodec::decode(expect, SaveCodec::encode(a), error, SaveCodec::Random::Session));
    expect.resumeLoaded();
    CHECK(slots.load(3, c, error) && SaveCodec::encode(c) == SaveCodec::encode(expect));
    CHECK(!slots.load(4, c, error) && !slots.save(9, a, "x", error));
    CHECK(!slots.hasAuto() && slots.saveAuto(b, error) && slots.hasAuto());
    CHECK(SaveCodec::decode(expect, SaveCodec::encode(b), error, SaveCodec::Random::Session));
    expect.resumeLoaded();
    CHECK(slots.loadAuto(c, error) && SaveCodec::encode(c) == SaveCodec::encode(expect));
    // An exact copy (the default) restores the generator as well.
    CHECK(SaveCodec::decode(c, SaveCodec::encode(a), error) && SaveCodec::encode(c) == SaveCodec::encode(a));

    // Options (round 39): defaults 1, Subtitle 0; joystick has three states.
    Settings settings;
    CHECK(settings.value[Settings::Views] == 1 && settings.subtitle == 0);
    settings.toggle(Settings::Views);
    settings.toggle(Settings::Joystick);
    settings.toggle(Settings::Joystick);
    CHECK(settings.value[Settings::Views] == 0 && settings.value[Settings::Joystick] == 0);
    settings.toggle(Settings::Joystick);
    CHECK(settings.value[Settings::Joystick] == 1); // 1 -> 2 -> 0 -> 1
    const auto settingsFile = dir / "config" / "settings.ini";
    CHECK(saveSettings(settingsFile, settings, error));
    const Settings back = loadSettings(settingsFile);
    CHECK(back.value == settings.value && back.subtitle == 0 && back.pause == 0 && back.showIntro == 1);
    CHECK(Settings::decode("[Setup]\nShowIntro=0\n").showIntro == 0);
    // [Player] P0-P7 (round 142, seg1:02CE / 041E): defaults 1, 2, 0 ..., kept through
    // encode / decode; values other than 0-2 read as the default.
    {
        Settings p;
        CHECK((p.players == std::array<int, 8>{1, 2, 0, 0, 0, 0, 0, 0}));
        p.players = {2, 0, 1, 1, 0, 2, 0, 1};
        CHECK(Settings::decode(p.encode()).players == p.players);
        const Settings odd = Settings::decode("[Player]\nP0=0\nP1=7\nP3=2\nP8=1\n");
        CHECK((odd.players == std::array<int, 8>{0, 2, 0, 2, 0, 0, 0, 0}));
    }
    // [Default] Rounds (round 108, window TEMP): default 99, kept through encode / decode.
    {
        Settings r;
        CHECK(r.rounds == 99);
        r.rounds = 250;
        CHECK(Settings::decode(r.encode()).rounds == 250 && Settings::decode("[Default]\nRounds=12\n").rounds == 12);
        // [Display] TextSmoothing (round 110): 0..2, default and bad values 1.
        CHECK(r.textSmoothing == 1 && Settings::decode("TextSmoothing=2\n").textSmoothing == 2);
        CHECK(Settings::decode("TextSmoothing=0\n").textSmoothing == 0 && Settings::decode("TextSmoothing=5\n").textSmoothing == 1);
        r.textSmoothing = 0;
        CHECK(Settings::decode(r.encode()).textSmoothing == 0);
    }
    CHECK(Settings::decode("Pause=3\n").pause == 3 && Settings::decode("Pause=9\n").pause == 0);
    CHECK(Settings::decode("Views=7\nMidi=x\nWave=0\n").value[Settings::Views] == 1);
    CHECK(Settings::decode("Wave=0\n").value[Settings::Wave] == 0 && loadSettings(dir / "none.ini").value[0] == 1);
    // [Display] (round 63): window by default, whole-number scaling on.
    CHECK(!back.fullscreen && back.integerScale && !back.widescreen); // widescreen is optional, off
    CHECK(back.musicVolume == 100 && back.effectsVolume == 100 && back.voiceVolume == 100);
    {
        Settings levels;
        levels.musicVolume = 30;
        levels.effectsVolume = 80;
        levels.voiceVolume = 0;
        const Settings read = Settings::decode(levels.encode());
        CHECK(read.musicVolume == 30 && read.effectsVolume == 80 && read.voiceVolume == 0);
        CHECK(Settings::decode("MusicVolume=101\nEffectsVolume=-1\nVoiceVolume=x\n").musicVolume == 100
              && Settings::decode("EffectsVolume=-1\n").effectsVolume == 100);
    }
    CHECK(back.masterVolume == 100 && Settings::decode("MasterVolume=35\n").masterVolume == 35
          && Settings::decode("MasterVolume=300\n").masterVolume == 100);
    CHECK(back.animationTempo == 1 && back.computerTempo == 1 && Settings::decode("AnimationTempo=4\n").animationTempo == 2
          && Settings::decode("ComputerTempo=4\n").computerTempo == 4 && Settings::decode("ComputerTempo=3\n").computerTempo == 1
          && Settings::decode("AnimationTempo=3\n").animationTempo == 1 && Settings::decode("AnimationTempo=2\n").animationTempo == 2);
    { // The computer's Return pause (seg6:0F60(1000) = 31 passes of 20 ms) at Computerzüge.
        Settings t;
        t.pause = 3; // no pause factor on game passes
        CHECK(t.computerPauseMs(620) == 620);
        t.computerTempo = 2;
        CHECK(t.computerPauseMs(620) == 310);
        t.computerTempo = 4;
        CHECK(t.computerPauseMs(620) == 155);
        t.computerTempo = 0; // never a division by zero
        CHECK(t.computerPauseMs(620) == 620);
    }
    settings.fullscreen = true;
    settings.integerScale = false;
    settings.widescreen = true;
    settings.animationTempo = 2;
    settings.computerTempo = 4;
    settings.masterVolume = 55;
    CHECK(saveSettings(settingsFile, settings, error));
    const Settings shown = loadSettings(settingsFile);
    CHECK(shown.fullscreen && !shown.integerScale && shown.widescreen && shown.animationTempo == 2 && shown.computerTempo == 4 && shown.masterVolume == 55 && shown.value == settings.value);
    // The former name's user files are copied once into the new folders (round 126).
    {
        namespace fs = std::filesystem;
        const fs::path base = dir / "xdg";
        fs::create_directories(base / "dtvr-recomb" / "saves");
        std::ofstream(base / "dtvr-recomb" / "saves" / "slot1.sav") << "alt";
        std::ofstream(base / "dtvr-recomb" / "settings.ini") << "Wave=0\n";
        std::string err;
        CHECK(adoptFormerName(base / "dtvr-recomp" / "saves", err) && fs::exists(base / "dtvr-recomp" / "saves" / "slot1.sav"));
        CHECK(fs::exists(base / "dtvr-recomb" / "saves" / "slot1.sav")); // copied, not moved
        CHECK(adoptFormerName(base / "dtvr-recomp" / "settings.ini", err)
              && loadSettings(base / "dtvr-recomp" / "settings.ini").value[Settings::Wave] == 0);
        std::ofstream(base / "dtvr-recomb" / "settings.ini") << "Wave=1\nMidi=0\n";
        CHECK(adoptFormerName(base / "dtvr-recomp" / "settings.ini", err) // the new file is kept
              && loadSettings(base / "dtvr-recomp" / "settings.ini").value[Settings::Midi] == 1);
        CHECK(adoptFormerName(base / "dtvr-recomp" / "music.ini", err) && !fs::exists(base / "dtvr-recomp" / "music.ini"));
        CHECK(adoptFormerName(base / "other" / "x.ini", err));
    }
    std::filesystem::remove_all(dir);

    // Format 10 (recomp): the network players' slots and names.
    {
        Game net(board, towns, 3, 2, 11, 3);
        std::array<std::string, kPlayerSlots> seats;
        seats[1] = "Bert";
        seats[2] = "Anna \xC3\x84";
        net.setNetworkSeats(seats);
        const std::string text = SaveCodec::encode(net);
        CHECK(text.find("\nnetwork 1 42657274\n") != std::string::npos && text.find("\nnetwork 2 ") != std::string::npos);
        Game back(board, towns, 1, 0, 3, 1);
        CHECK(SaveCodec::decode(back, text, error) && back.networkSeats() == seats && back.hasNetworkSeats());
        CHECK(SaveCodec::encode(back) == text);
        // A save without network players has none; a format 9 save loads without them.
        CHECK(SaveCodec::decode(back, saved, error) && !back.hasNetworkSeats());
        std::string v9 = text;
        for (size_t n; (n = v9.find("\nnetwork ")) != std::string::npos;) v9.erase(n, v9.find('\n', n + 1) - n);
        v9.replace(0, v9.find('\n'), "DTVR-RECOMP-SAVE 9");
        CHECK(SaveCodec::decode(back, v9, error) && !back.hasNetworkSeats());
        std::string early = text; // a network record in a format 9 save
        early.replace(0, early.find('\n'), "DTVR-RECOMP-SAVE 9");
        CHECK(!SaveCodec::decode(back, early, error));
        for (const char* bad : {"network 1 4265727\n", "network 1 zz\n", "network 9 42\n", "network 1 0a\n",
                                "network 1\n", "network 5 42\n" /* a free slot */}) {
            std::string b = text;
            b.insert(b.find("\nturn ") + 1, bad);
            if (std::string(bad) == "network 1 4265727\n" || std::string(bad) == "network 1 zz\n"
                || std::string(bad) == "network 1 0a\n" || std::string(bad) == "network 1\n")
                b.erase(b.find("network 1 42657274\n"), 19); // replace the good one
            Game c(board, towns, 1, 0, 3, 1);
            CHECK(!SaveCodec::decode(c, b, error));
        }
        // Not UTF-8 / a C1 control: refused (the protocol's rule for names).
        for (const char* bad : {"network 3 c328\n", "network 3 c285\n", "network 3 eda080\n"}) {
            std::string b = text;
            b.insert(b.find("\nturn ") + 1, bad);
            Game c(board, towns, 1, 0, 3, 1);
            CHECK(!SaveCodec::decode(c, b, error));
        }
        // The drivers' names, as rally.exe saves them with the player block (seg8:AA3D).
        Game named(board, towns, 3, 2, 11, 3);
        std::array<std::string, kPlayerSlots> drivers;
        for (int p = 0; p < kPlayerSlots; ++p) drivers[size_t(p)] = "Fahrer " + std::to_string(p);
        drivers[2] = "Zo\xC3\xAB Meander"; // UTF-8
        named.setPlayerNames(drivers);
        const std::string withNames = SaveCodec::encode(named);
        CHECK(withNames.find("\nname 0 4661687265722030\n") != std::string::npos);
        Game other(board, towns, 1, 0, 3, 1);
        CHECK(SaveCodec::decode(other, withNames, error) && other.playerNames() == drivers);
        CHECK(SaveCodec::encode(other) == withNames);
        for (const char* bad : {"name 0 41\n" /* twice */, "name 1 41414141414141414141414141414141414141\n" /* 19 */,
                                "name 1 ff\n", "name 1 09\n", "name 9 41\n", "name 1 \n"}) {
            std::string b = withNames;
            if (std::string(bad) != "name 0 41\n") b.erase(b.find("name 1 "), b.find('\n', b.find("name 1 ")) - b.find("name 1 ") + 1);
            b.insert(b.find("\nturn ") + 1, bad);
            Game c(board, towns, 1, 0, 3, 1);
            CHECK(!SaveCodec::decode(c, b, error));
        }
        std::string eighteen = withNames; // 18 characters are PLAYER's limit (seg1:0BB7)
        eighteen.erase(eighteen.find("name 1 "), eighteen.find('\n', eighteen.find("name 1 ")) - eighteen.find("name 1 ") + 1);
        eighteen.insert(eighteen.find("\nturn ") + 1, "name 1 414141414141414141414141414141414141\n");
        CHECK(SaveCodec::decode(other, eighteen, error) && other.playerNames()[1] == std::string(18, 'A'));
        // A format 9 save keeps the names the game has (older saves have none).
        std::string old9 = saved;
        old9.replace(0, old9.find('\n'), "DTVR-RECOMP-SAVE 9");
        CHECK(SaveCodec::decode(other, old9, error) && other.playerNames()[1] == std::string(18, 'A'));
        std::string name9 = withNames;
        name9.replace(0, name9.find('\n'), "DTVR-RECOMP-SAVE 9");
        CHECK(!SaveCodec::decode(other, name9, error));
        std::string twice = text;
        twice.insert(twice.find("\nturn ") + 1, "network 1 41\n");
        Game c(board, towns, 1, 0, 3, 1);
        CHECK(!SaveCodec::decode(c, twice, error));
    }

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("save_test: OK");
    return failures != 0;
}
