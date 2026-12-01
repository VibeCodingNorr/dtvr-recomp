// SPDX-License-Identifier: GPL-3.0-only
// Tests of the host's snapshot and log (src/snapshot.hpp, Authority::snapshot / log; stage
// A4): a snapshot round trip in every phase reached, the log replayed from the first
// snapshot with the state hash after every entry, snapshots restored at sampled revisions
// and played on to the same end, and refused random commands that change nothing.
#include "authority.hpp"
#include "save.hpp"
#include "snapshot.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 11;

// The ring of tests/authority_test.cpp: towns with four properties, yellow, money and
// card shop fields between them.
Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    static constexpr uint16_t odd[6] = {3, 1, 5, 2, 3, 5};
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? odd[size_t(i / 2)] : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 15000 * e + 1000 * i);
            t.entries[size_t(e)].words = {uint16_t(4 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

uint64_t nextId = 1;
Command make(const Authority& au, CommandKind kind, int a = 0, int b = -1) {
    Command c;
    c.session = kSession;
    c.id = nextId++;
    c.expectedRevision = au.revision();
    c.slot = Authority::actingSlot(au.game());
    c.client = au.control(c.slot).client;
    c.kind = kind;
    c.a = a;
    c.b = b;
    return c;
}

void drain(Game& g) { g.takeNotices(); g.takeSounds(); g.takeFilms(); g.takeMusic(); }

// One step of the host: the clock when no human acts, otherwise a command (mostly a
// sensible one, sometimes any).
void hostStep(Authority& au, std::minstd_rand& r, int& rejected) {
    const Game& g = au.game();
    auto pick = [&](int n) { return int(r() % uint32_t(n)); };
    using K = CommandKind;
    if (g.phase() == Game::Phase::Balance) { // the show's steps in its order (seg8:8E38 / 913D / 9605)
        if (!au.clock(ClockKind::BalanceAnnounce).result && !au.clock(ClockKind::BalanceSpeak).result
            && !au.clock(ClockKind::BalanceClose).result)
            au.clock(ClockKind::BalanceFinish);
        return;
    }
    const int acting = Authority::actingSlot(g);
    if (g.isComputer(acting)) {
        if (g.phase() == Game::Phase::Statement) au.clock(ClockStep{ClockKind::ComputerCall, K::CloseStatement, 0, -1});
        else if (g.phase() == Game::Phase::Risiko) au.clock(ClockKind::RisikoTick);
        else if (g.spinPending()) au.clock(ClockKind::FinishSpin);
        else if (!au.clock(ClockKind::ComputerAdvance).result && !g.computerTurnRunning()) au.clock(ClockKind::RunComputerTurn);
        return;
    }
    if (g.spinPending() && pick(3)) { au.clock(ClockKind::FinishSpin); return; }
    if (g.phase() == Game::Phase::Risiko && pick(3)) { au.clock(ClockKind::RisikoTick); return; }
    Command c;
    if (pick(6) == 0) c = make(au, K(pick(kCommandKinds)), pick(12) - 1, pick(12) - 1);
    else if (g.phase() == Game::Phase::Statement) c = make(au, K::CloseStatement);
    else if (g.phase() == Game::Phase::Risiko) c = make(au, pick(2) ? K::RisikoPress : K::RisikoStop);
    else if (g.spinPending()) c = make(au, K::CancelRoll, pick(2));
    else if (g.obstacleQuestion().card >= 0) c = make(au, K::AnswerObstacle, pick(2));
    else if (g.investmentOffer() != EventKind::None) c = make(au, pick(2) ? K::Invest : K::DeclineInvestment, 1000);
    else if (g.yellowCardPending()) c = make(au, K::DiscardForCard, pick(8));
    else if (g.forcedSale()) c = pick(2) ? make(au, K::ForcedSell, pick(7), pick(4)) : make(au, K::EndTurn);
    else if (g.phase() == Game::Phase::Roll) c = pick(6) ? make(au, K::Roll) : make(au, K::PlayCard, pick(8), pick(8));
    else if (g.phase() == Game::Phase::Move)
        c = g.arrivalDue() || g.lastFieldPending() ? make(au, K::PressReturn, 1) : make(au, K::Step, pick(3) ? 2 : 4);
    else if (g.atCardField() && pick(2)) c = make(au, K::SellCard, pick(8));
    else c = pick(4) ? make(au, K::EndTurn) : make(au, K::BuyProperty, pick(4));
    const uint64_t before = SnapshotCodec::hash(g), revision = au.revision();
    const CommandResult res = au.submit(c);
    if (!res.accepted) {
        ++rejected;
        CHECK(SnapshotCodec::hash(g) == before && au.revision() == revision); // a refused command changes nothing
    }
}

std::unique_ptr<Game> fresh(const Board& board, const std::vector<Town>& towns,
                            const std::array<uint8_t, kPlayerSlots>& slots, uint16_t seed) {
    std::unique_ptr<Game> g(new Game(board, towns, slots, 30, seed));
    g->setSpinPresentation(true);
    g->setArrivalConfirm(true);
    g->setStatementWindow(true);
    g->setBalanceWindow(true);
    std::array<std::string, kPlayerSlots> names;
    for (int p = 0; p < kPlayerSlots; ++p) names[size_t(p)] = "Fahrer " + std::to_string(p) + " Ä";
    g->setPlayerNames(names);
    return g;
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    std::set<int> phases;
    int entries = 0, rejected = 0, restores = 0;
    const std::array<std::array<uint8_t, kPlayerSlots>, 2> setups{{{1, 1, 2, 0, 0, 0, 0, 0}, {2, 2, 2, 0, 0, 0, 0, 0}}};
    for (uint16_t seed = 1; seed <= 4; ++seed) {
        const auto& slots = setups[size_t(seed % 2)];
        std::unique_ptr<Game> game = fresh(board, towns, slots, seed);
        Authority au(*game, kSession);
        au.setLogging(true);
        const std::string start = au.snapshot();
        std::vector<std::pair<size_t, uint64_t>> hashes; // {log size, hash} after each host step
        std::vector<std::pair<size_t, std::string>> samples; // snapshots at sampled log positions
        std::minstd_rand r(seed * 31u + 7u);
        for (int i = 0; i < 4000 && game->phase() != Game::Phase::GameOver; ++i) {
            const size_t logged = au.log().size();
            hostStep(au, r, rejected);
            drain(*game);
            if (au.log().size() == logged) continue;
            hashes.emplace_back(au.log().size(), SnapshotCodec::hash(*game));
            CHECK(au.log().back().revision == au.revision());
            phases.insert(int(game->phase()));
            // The round trip in this phase.
            Game copy(*fresh(board, towns, slots, seed));
            std::string error;
            const bool decoded = SnapshotCodec::decode(copy, SnapshotCodec::encode(*game), error);
            CHECK(decoded);
            if (!decoded) std::fprintf(stderr, "%s\n", error.c_str());
            CHECK(SnapshotCodec::hash(copy) == hashes.back().second);
            if (au.log().size() % 97 == 0) samples.emplace_back(au.log().size(), au.snapshot());
        }
        entries += int(au.log().size());
        // Replay from the first snapshot, entry by entry.
        {
            std::unique_ptr<Game> again = fresh(board, towns, slots, seed);
            Authority ra(*again, kSession);
            std::string error;
            CHECK(ra.restore(start, error));
            size_t next = 0;
            for (size_t k = 0; k < au.log().size(); ++k) {
                Authority::replay(*again, au.log()[k]);
                drain(*again);
                if (next >= hashes.size() || hashes[next].first != k + 1) continue; // inside one host step
                if (SnapshotCodec::hash(*again) != hashes[next++].second) {
                    std::fprintf(stderr, "seed %u: replay differs at entry %zu\n", unsigned(seed), k);
                    ++failures;
                    break;
                }
            }
        }
        // A snapshot restored at a sampled revision and played on gives the same end.
        for (const auto& [position, text] : samples) {
            std::unique_ptr<Game> again = fresh(board, towns, slots, seed);
            Authority ra(*again, kSession);
            std::string error;
            CHECK(ra.restore(text, error));
            CHECK(ra.revision() == au.log()[position - 1].revision);
            for (size_t k = position; k < au.log().size(); ++k) Authority::replay(*again, au.log()[k]);
            CHECK(SnapshotCodec::hash(*again) == SnapshotCodec::hash(*game));
            ++restores;
        }
    }
    std::printf("entries %d, refused %d, restores %d, phases", entries, rejected, restores);
    for (int p : phases) std::printf(" %d", p);
    std::printf("\n");
    CHECK(entries > 1000 && restores > 5);
    for (Game::Phase p : {Game::Phase::Roll, Game::Phase::Move, Game::Phase::Arrived, Game::Phase::Balance,
                          Game::Phase::Statement})
        CHECK(phases.count(int(p)));
    // Malformed snapshots are refused and leave the game unchanged.
    {
        std::unique_ptr<Game> g = fresh(board, towns, setups[0], 5);
        const std::string good = SnapshotCodec::encode(*g);
        const uint64_t before = SnapshotCodec::hash(*g);
        std::string error;
        for (const std::string& bad : {std::string(), std::string("dtvr-snapshot 2\nend\n"),
                                        good.substr(0, good.size() / 2), good.substr(0, good.find("\nflags")) + "\nend\n"}) {
            CHECK(!SnapshotCodec::decode(*g, bad, error) && !error.empty());
            CHECK(SnapshotCodec::hash(*g) == before);
        }
        std::string wrong = good;
        wrong.replace(wrong.find("\nphase ") + 7, 1, "9");
        CHECK(!SnapshotCodec::decode(*g, wrong, error) && SnapshotCodec::hash(*g) == before);
        Authority au(*g, kSession);
        Authority other(*g, kSession + 1);
        CHECK(!other.restore(au.snapshot(), error)); // another session's snapshot
        // Cut after the slot line (no newline), a slot table that does not fit the game
        // (the active player Open), a counter at INT_MAX and a route outside the board.
        const std::string full = au.snapshot();
        const size_t controls = full.find("\ncontrols");
        const size_t lineEnd = full.find('\n', controls + 1);
        for (const std::string& bad : {full.substr(0, lineEnd), full.substr(0, controls + 1)}) {
            error.clear();
            CHECK(!au.restore(bad, error) && !error.empty() && SnapshotCodec::hash(*g) == before);
        }
        std::string open = full;
        const int me = g->currentPlayer();
        const size_t slotAt = controls + 10 + size_t(me) * 4; // "controls" then "c k" pairs
        CHECK(open.substr(slotAt, 3) == "1 0");
        open.replace(slotAt, 3, "0 0");
        CHECK(!au.restore(open, error) && SnapshotCodec::hash(*g) == before);
        auto withRecord = [&](const std::string& text, const std::string& key, const std::string& line) {
            std::string t = text;
            const size_t at = t.find("\n" + key + " ");
            const size_t end = t.find('\n', at + 1);
            t.replace(at + 1, end - at - 1, line);
            return t;
        };
        CHECK(!SnapshotCodec::decode(*g, withRecord(good, "flags", "flags 0 0 0 0 0 0 -1 0 0 2147483647 1024"), error));
        CHECK(!SnapshotCodec::decode(*g, withRecord(good, "serials", "serials 0 2147483647 -1 -1 0 0"), error));
        CHECK(!SnapshotCodec::decode(*g, withRecord(good, "airoute", "airoute 1 13"), error)); // 13 fields: 0..12
        CHECK(!SnapshotCodec::decode(*g, withRecord(good, "aitown", "aitown 1 99 0 0"), error)); // no town 99
        CHECK(SnapshotCodec::decode(*g, withRecord(good, "airoute", "airoute 1 12"), error));
        CHECK(SnapshotCodec::decode(*g, good, error) && SnapshotCodec::hash(*g) == before);
    }
    // Saves are unchanged: a save of the snapshot's game is the save of the game.
    {
        std::unique_ptr<Game> g = fresh(board, towns, setups[0], 6), h = fresh(board, towns, setups[0], 6);
        std::string error;
        CHECK(SnapshotCodec::decode(*h, SnapshotCodec::encode(*g), error));
        CHECK(SaveCodec::encode(*g) == SaveCodec::encode(*h) && h->playerNames() == g->playerNames());
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
