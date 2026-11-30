// SPDX-License-Identifier: GPL-3.0-only
// The turn start seg2:0407 runs for every candidate of nextPlayer (seg2:06FC), a sleeper
// included: seg8:1624 (seg2:07EF / 07FC), then seg2:0407 (07F4 / 0801), then the sit-out
// check seg2:089D (0806), which loops back to seg2:0732 (0815) behind the one clear of
// bit 3 (seg2:072D). A sleeper holding Dr. Drago counts his countdown down (seg2:049F ->
// B3A4) and has his hand compacted (seg2:0473 -> 3CF1) before his message 1010 +
// random(2) (seg2:09B3, shown 0A0D).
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

static uint32_t rngState(const Game& game) {
    return uint32_t(std::stoul(findLine(SaveCodec::encode(game), "rng ").substr(4)));
}

// A ring of 13 blue fields with the towns London (0) and Rom (12).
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

// Player 0 has driven and stands on his field; player 1 holds Dr. Drago (form 0,
// countdown 1) with `flags1`, his first hand card moved to slot 1; the event
// countdown is high, so seg8:1624 draws nothing.
static bool prepare(Game& g, uint16_t flags1, uint8_t& card) {
    g.setRandomEvents(false);
    if (g.currentPlayer() != 0 || !g.roll()) return false;
    const int n = g.allowance();
    for (int i = 0; i < n; ++i) g.step(Direction::Right);
    if (g.phase() != Game::Phase::Arrived) return false;
    std::string save = SaveCodec::encode(g);
    const std::string player1 = findLine(save, "player 1 ");
    std::istringstream p1(player1.substr(9));
    int status = 0, flags = 0, field = 0;
    p1 >> status >> flags >> field;
    save = replaceLine(save, "player 1 ", "player 1 " + std::to_string(status) + ' ' + std::to_string(flags1) + ' '
                                              + std::to_string(field));
    save = replaceLine(save, "drago ", "drago 1 0 1");
    save = replaceLine(save, "events ", "events 0 50 0");
    std::istringstream h(findLine(save, "hand 1 ").substr(7));
    int slots[8];
    for (int& s : slots) h >> s;
    card = uint8_t(slots[0]);
    std::string hand = "hand 1 255 " + std::to_string(slots[0]);
    for (int i = 2; i < 8; ++i) hand += " 255";
    save = replaceLine(save, "hand 1 ", hand);
    std::string error;
    if (!SaveCodec::decode(g, save, error)) { std::fprintf(stderr, "decode: %s\n", error.c_str()); return false; }
    g.takeNotices();
    g.takeSounds();
    return g.phase() == Game::Phase::Arrived && card != Deck::kTaken;
}

int main() {
    // The rules: events, turn start, then the sit-out check, for each candidate.
    {
        std::vector<PlayerSlot> players(kPlayerSlots);
        players[0].status = players[1].status = players[2].status = 1;
        players[1].flags = 0x4 | 0x8;
        players[0].flags = 0x8;
        Calendar cal;
        MsRandom rng(5);
        std::vector<std::string> log;
        TurnHooks hooks;
        hooks.afterPlayerChange = [&](int p) { log.push_back("events " + std::to_string(p)); };
        hooks.turnStart = [&](int p) { log.push_back("start " + std::to_string(p)); };
        hooks.announce = [&](const SitOutText& t) { log.push_back("text " + std::to_string(t.player)); };
        hooks.afterSitOut = [&](int p) { log.push_back("drago " + std::to_string(p)); };
        const TurnChange tc = nextPlayer(players, 0, cal, rng, hooks);
        const std::vector<std::string> expect{"events 1", "start 1", "text 1", "drago 1", "events 2", "start 2"};
        CHECK(tc.player == 2 && log == expect);
        CHECK(players[0].flags == 0 && players[1].flags == 0x8); // seg2:072D only for player 0
    }

    std::vector<Town> towns;
    const Board board = ring(towns);
    int sleepers = 0, normals = 0;
    for (uint16_t seed = 1; seed < 400 && (sleepers < 20 || normals < 20); ++seed) {
        // A sleeper (bit 2, Schlafen) with Dr. Drago: his turn start runs first.
        {
            Game g(board, towns, 3, 0, seed);
            uint8_t card = 0;
            if (prepare(g, 0x4, card)) {
                const int serial = g.turnSerial(), changes = g.dragoFormChanges();
                MsRandom ref;
                ref.setState(rngState(g));
                const int countdown = ref.random(3) + 4; // seg2:B48D
                const int side = ref.random(3);          // seg2:9804 -> 459E
                const int text = 1010 + ref.random(2);   // seg2:09B3
                CHECK(g.endTurn());
                CHECK(g.currentPlayer() == 2 && g.phase() == Game::Phase::Roll);
                CHECK(g.turnSerial() == serial + 1);     // one autosave / centring: the final player's
                CHECK(g.drago().form == 1 && g.dragoFormChanges() == changes + 1 && g.dragoStartSide() == side);
                // Dr. Drago acted afterwards (seg2:0A15): his countdown is not touched there.
                CHECK(g.drago().countdown == countdown);
                CHECK(g.players()[1].flags == 0);
                // The screen peeks only below the stop's notice limit (stop_order.hpp): a change
                // message held behind the announcement does not show its player early.
                const Notice* next = g.peekNotice();
                CHECK(next && next->candidate == 1);
                if (next) CHECK(g.peekNotice(next->seq) == nullptr && g.peekNotice(next->seq + 1) == next);
                const auto notices = g.takeNotices();
                // Compacted before Dr. Drago's action: the card is in slot 0, unless he tore
                // it there (seg2:BE05 random(0) picks slot 0, texts 3051-3058; with the gap
                // left in slot 0 he would have given a property away instead, seg2:BE96).
                bool torn = false;
                for (const Notice& n : notices) torn |= n.text >= 3051 && n.text <= 3058;
                CHECK(torn ? g.hand(1)[0] == Deck::kTaken : g.hand(1)[0] == card);
                CHECK(!notices.empty());
                if (!notices.empty()) {
                    CHECK(notices[0].text == text);
                    CHECK(notices[0].candidate == 1 && notices[0].started == 1); // portrait / centring
                }
                for (const Notice& n : notices) CHECK(n.candidate == 1 && n.started == 1); // his Drago action too
                ++sleepers;
            }
        }
        // No sleeper: the same draws as before, at the final player's turn start.
        {
            Game g(board, towns, 3, 0, seed);
            uint8_t card = 0;
            if (prepare(g, 0, card)) {
                const int serial = g.turnSerial();
                MsRandom ref;
                ref.setState(rngState(g));
                const int countdown = ref.random(3) + 4;
                const int side = ref.random(3);
                CHECK(g.endTurn());
                CHECK(g.currentPlayer() == 1 && g.turnSerial() == serial + 1);
                CHECK(g.drago().countdown == countdown && g.dragoStartSide() == side && g.drago().form == 1);
                CHECK(rngState(g) == ref.state());
                CHECK(g.hand(1)[0] == card && g.hand(1)[1] == Deck::kTaken);
                CHECK(g.takeNotices().empty());
                ++normals;
            }
        }
    }
    CHECK(sleepers >= 20 && normals >= 20);

    // At a reached destination the announcement (seg2:1486) and Dr. Drago's placement
    // (seg2:146D) precede nextPlayer (seg2:161D): a sleeper's change messages are numbered
    // after the announcement, so the window holds them (and the screen does not peek at
    // them) until it has run. The computer path: settleFieldFollowUp, then endTurn.
    {
        std::vector<Town> forkTowns(3);
        Board fork;
        fork.fields.resize(3);
        for (int i = 0; i < 3; ++i) {
            fork.fields[size_t(i)].kind = 6;
            fork.fields[size_t(i)].x = uint8_t(i * 4);
            forkTowns[size_t(i)].x = uint8_t(i * 4);
            forkTowns[size_t(i)].name = i == 0 ? "London" : "T" + std::to_string(i);
        }
        fork.fields[0].next = {Field::kNone, 1, 2, Field::kNone};
        fork.fields[1].next[3] = 0;
        int checked = 0;
        for (uint16_t seed = 1; seed < 4000 && checked < 4; ++seed) {
            Game g(fork, forkTowns, 2, 2, seed, 1, nullptr, nullptr, false);
            g.setRandomEvents(false);
            if (g.destination() != 1 || g.currentPlayer() != 0) continue;
            std::string save = SaveCodec::encode(g);
            std::istringstream p1(findLine(save, "player 1 ").substr(9));
            int status = 0, flags = 0, field = 0;
            p1 >> status >> flags >> field;
            save = replaceLine(save, "player 1 ", "player 1 " + std::to_string(status) + " 4 " + std::to_string(field));
            std::string error;
            if (!SaveCodec::decode(g, save, error)) { std::fprintf(stderr, "decode: %s\n", error.c_str()); continue; }
            g.setRandomEvents(false);
            if (!g.roll() || g.allowance() != 1 || !g.step(Direction::Right)) continue;
            g.settleFieldFollowUp();
            const int announced = g.announceNotice();
            CHECK(g.announceSerial() > 0 && g.endTurn());
            const Notice* next = g.peekNotice(announced);
            CHECK(!next || next->candidate < 0);
            bool sleeper = false;
            for (const Notice& n : g.takeNotices())
                if (n.candidate >= 0) {
                    sleeper = true;
                    CHECK(n.seq >= announced && n.candidate == 1);
                }
            CHECK(sleeper);
            ++checked;
        }
        CHECK(checked == 4);
    }

    // Messages outside the player change carry no change players.
    {
        Game g(board, towns, 2, 0, 3);
        g.setRandomEvents(false);
        if (g.roll()) {
            const int n = g.allowance();
            for (int i = 0; i < n; ++i) g.step(Direction::Right);
        }
        for (const Notice& n : g.takeNotices()) CHECK(n.candidate == -1 && n.started == -1);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
