// SPDX-License-Identifier: GPL-3.0-only
// Game-level tests for the cards added in round 13 and the investment offer.
#include "card_window_choice.hpp"
#include "estates.hpp"
#include "game.hpp"
#include "risiko_ticker.hpp"
#include "rules.hpp"
#include "save.hpp"
#include "worldmap.hpp"

#include <cstdio>
#include <memory>
#include <vector>
#include <sstream>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Ring of 13 fields ten cells apart: London (kind 6) at 0, Rom (kind 6) at 12,
// small towns (kind 4) with one property worth 10,000 between.
static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10); f.kind = 4;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    towns.resize(13);
    towns[0].x = 0; towns[0].name = "London";
    towns[1].x = 120; towns[1].name = "Rom";
    for (int i = 1; i < 12; ++i) {
        towns[size_t(i + 1)].x = uint16_t(i * 10);
        towns[size_t(i + 1)].name = "Stadt";
        towns[size_t(i + 1)].entries[0].name = "Haus";
        towns[size_t(i + 1)].entries[0].value = 10000;
    }
    return b;
}

// Spin and drive right until the move ends.
static void driveRight(Game& g) {
    g.roll();
    while (g.phase() == Game::Phase::Move) g.step(Direction::Right);
}

// First seed whose starting hand of `player` (8 cards) contains a card of `type`.
static std::unique_ptr<Game> gameWithCard(const Board& b, const std::vector<Town>& t, int players, int player,
                                          int type, int& slot) {
    for (uint16_t seed = 1; seed < 5000; ++seed) {
        auto g = std::make_unique<Game>(b, t, players, 0, seed, 8, nullptr, nullptr, false);
        g->setRandomEvents(false);
        for (int s = 0; s < 8; ++s)
            if (g->deck().typeOfSlot(g->hand(player)[size_t(s)]) == type) { slot = s; return g; }
    }
    return nullptr;
}

// Sets the flags of player 0 through the save, as the game would have them.
static bool setFlags0(Game& g, int flags) {
    std::istringstream in(SaveCodec::encode(g));
    std::string out, line;
    while (std::getline(in, line)) {
        if (line.rfind("player 0 ", 0) == 0) {
            std::istringstream p(line.substr(9));
            int status = 0, old = 0, field = 0;
            p >> status >> old >> field;
            line = "player 0 " + std::to_string(status) + ' ' + std::to_string(flags) + ' ' + std::to_string(field);
        }
        out += line + "\n";
    }
    std::string error;
    return SaveCodec::decode(g, out, error);
}

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    int slot = -1;

    // Nägel (18): obstacle two cells away in the chosen direction; no nextPlayer, but
    // seg3:1E42-1E50 posts WM_COMMAND 0x2710: one reel for the player (seg4:0A27).
    if (auto g = gameWithCard(board, towns, 1, 0, 18, slot)) {
        CHECK(!g->playCard(slot, 1));                 // no road upwards
        const int spins = g->spinSerial();
        CHECK(g->playCard(slot, 2));
        CHECK(g->obstacles().count() == 1 && g->obstacles().slots()[0].type == kNails);
        CHECK(g->spinSerial() == spins + 1 && g->lastReels().size() == 1);
        CHECK(g->phase() == Game::Phase::Move && g->currentPlayer() == 0);
    } else CHECK(false);

    // Schlafen (16, seg3:1B0A): flag 0x04 on the target, the film (seg3:1B97), then
    // WM_COMMAND 0x2710 (seg3:1BC2-1BD0): the player who played it spins one reel, which
    // is not taken back (seg4:0A27 -> seg2:6426(1, 5, 0)). The target's next turn is only
    // a message at the player change (seg2:099B-0A1A, text 1010 + random(2)): no spin.
    if (auto g = gameWithCard(board, towns, 3, 0, 16, slot)) {
        g->setSpinPresentation(true);
        g->takeFilms();
        const int spins = g->spinSerial();
        CHECK(g->playCard(slot, 2) && (g->players()[2].flags & 0x04));
        CHECK(g->spinSerial() == spins + 1 && g->lastReels().size() == 1);
        CHECK(g->spinPending() && !g->rollCancellable());
        CHECK(g->currentPlayer() == 0 && g->phase() == Game::Phase::Roll);
        const auto films = g->takeFilms();
        CHECK(films.size() == 1 && films[0].film == 2 && films[0].loops == 10);
        CHECK(g->finishSpin() && g->phase() == Game::Phase::Move);
        while (g->phase() == Game::Phase::Move) g->step(Direction::Right);
        CHECK(g->endTurn() && g->currentPlayer() == 1);
        CHECK(g->roll() && g->spinSerial() == spins + 2 && g->finishSpin());
        while (g->phase() == Game::Phase::Move) g->step(Direction::Right);
        g->takeNotices();
        g->takeSounds();
        CHECK(g->endTurn() && g->currentPlayer() == 0 && g->phase() == Game::Phase::Roll);
        // seg2:09F9: Schlaf01 once (seg1:2C9B(5, 0x14, 0), WaveMixPlay wLoops 0) on channel 5.
        int snores = 0;
        for (const SoundCue& c : g->takeSounds()) snores += c.sound == 20 ? (c.channel == 5 && c.loops == 0 ? 1 : 100) : 0;
        CHECK(snores == 1);
        bool slept = false;
        for (const Notice& n : g->takeNotices()) slept |= n.text >= 1010 && n.text <= 1012; // random(2): 0..2
        CHECK(slept && !(g->players()[2].flags & 0x04));
        CHECK(g->spinSerial() == spins + 2 && !g->spinPending()); // the skipped turn spins nothing
    } else CHECK(false);

    // Nägel on a sea field (rounds 75 / 85, seg3:1CCF): no direction, no obstacle, Platsch and
    // text 5500; the card is used. Field 0 (cell 0 / 0) is a sea field here.
    {
        std::vector<uint8_t> pit(0x4000, 0);
        pit[(0x1000 + 9) * 2] = TileProperties::kField | TileProperties::kWater; // a sea field (0x09)
        const TileProperties props(pit);
        std::vector<uint8_t> mapData(262144, 0);
        mapData[0] = 9; // layer 0, cell (0, 0): tile 9
        const WorldMap map(mapData);
        std::unique_ptr<Game> g;
        int nails = -1;
        for (uint16_t seed = 1; seed < 5000 && !g; ++seed) {
            auto c = std::make_unique<Game>(board, towns, 1, 0, seed, 8, &map, &props, false);
            c->setRandomEvents(false);
            for (int s = 0; s < 8 && nails < 0; ++s)
                if (c->deck().typeOfSlot(c->hand(0)[size_t(s)]) == 18) nails = s;
            if (nails >= 0) g = std::move(c);
        }
        CHECK(g != nullptr);
        if (g) {
            CHECK(g->nailsInWater());
            const int cards = g->handCount(0);
            g->takeNotices();
            g->takeSounds();
            CHECK(g->playCard(nails, 0) && g->obstacles().count() == 0 && g->handCount(0) == cards - 1);
            bool text = false, splash = false;
            for (const Notice& n : g->takeNotices()) text |= n.text == 5500;
            for (const SoundCue& c : g->takeSounds()) splash |= c.channel == 5 && c.sound == 0x12;
            CHECK(text && splash);
            CHECK(g->lastReels().size() == 1 && g->phase() != Game::Phase::Risiko); // 0x2710 (seg3:1E50)
        }
    }

    // [Setup] TimeOut (round 102, seg2:3ABD / 3B0E): "2 Felder" gives (2 + 2) * 5 = 20
    // seconds, then 500 per second for ten seconds, then 750; the turn end stops it.
    {
        std::unique_ptr<Game> g;
        int slot = -1;
        for (uint16_t seed = 1; seed < 20000 && !g; ++seed) {
            auto c = std::make_unique<Game>(board, towns, 1, 3, seed, 8, nullptr, nullptr, false);
            c->setRandomEvents(false);
            for (int k = 0; k < 8 && slot < 0; ++k)
                if (c->deck().typeOfSlot(c->hand(0)[size_t(k)]) == 30) slot = k;
            if (slot >= 0) g = std::move(c);
        }
        CHECK(g != nullptr);
        if (g) {
            g->setTimeLimit(true);
            CHECK(g->playCard(slot, -1) && g->timeLimitRunning());
            int up = -1;
            for (int i = 0; i < 20; ++i) up = g->timeLimitSecond();
            CHECK(up == 0x22);
            const double cash = g->cash(0);
            for (int i = 0; i < 10; ++i) CHECK(g->timeLimitSecond() == 0x15);
            CHECK(g->cash(0) == cash - 5000);
            g->timeLimitSecond();
            CHECK(g->cash(0) == cash - 5750);
            for (int guard = 0; guard < 50 && g->currentPlayer() == 0; ++guard) {
                if (g->phase() == Game::Phase::Move) g->step(Direction::Right);
                else g->endTurn();
            }
            CHECK(!g->timeLimitRunning() && g->timeLimitSecond() == -1);
        }
    }

    // The main window's Return (seg4:01EA -> seg2:0BC3): it ends the TimeOut timer
    // (seg2:0CEE) and Verdoppeln (seg2:0CE8) in the Roll and Move phases, runs only a due
    // arrival on the cell grid, and never ends a turn or rolls.
    for (const bool confirm : {true, false}) {
        std::unique_ptr<Game> g;
        int slot = -1;
        for (uint16_t seed = 1; seed < 20000 && !g; ++seed) {
            auto c = std::make_unique<Game>(board, towns, 1, 3, seed, 8, nullptr, nullptr, false);
            c->setRandomEvents(false);
            for (int k = 0; k < 8 && slot < 0; ++k)
                if (c->deck().typeOfSlot(c->hand(0)[size_t(k)]) == 30) slot = k;
            if (slot >= 0) g = std::move(c);
        }
        CHECK(g != nullptr);
        if (!g) continue;
        g->setTimeLimit(true);
        g->setArrivalConfirm(confirm);
        CHECK(g->playCard(slot, -1) && g->timeLimitRunning() && g->phase() == Game::Phase::Move);
        if (confirm) {
            CHECK(g->step(Direction::Right) && !g->arrivalDue());
            CHECK(!g->pressReturn() && g->phase() == Game::Phase::Move && !g->timeLimitRunning());
            CHECK(g->currentPlayer() == 0 && g->stepsTaken() == 1);
            CHECK(g->step(Direction::Right) && g->arrivalDue());
            CHECK(!g->pressReturn(false) && g->phase() == Game::Phase::Move); // between cells
            CHECK(g->pressReturn() && g->phase() == Game::Phase::Arrived);
        } else { // the arrival at once has the same Return effects (computer, terminal)
            while (g->phase() == Game::Phase::Move) CHECK(g->step(Direction::Right));
            CHECK(g->phase() == Game::Phase::Arrived && !g->timeLimitRunning());
        }
        // In the field action seg2:0BC3 is still running (DS:1A2A): nothing, no turn end.
        CHECK(!g->pressReturn() && g->phase() == Game::Phase::Arrived && g->currentPlayer() == 0);
    }
    {
        std::unique_ptr<Game> g;
        int twice = -1, move = -1;
        for (uint16_t seed = 1; seed < 20000 && !g; ++seed) {
            auto c = std::make_unique<Game>(board, towns, 1, 0, seed, 8, nullptr, nullptr, false);
            c->setRandomEvents(false);
            twice = move = -1;
            for (int k = 0; k < 8; ++k) {
                const int type = c->deck().typeOfSlot(c->hand(0)[size_t(k)]);
                if (type == 40) twice = k;
                else if (cardKind(type) == CardKind::Movement) move = k;
            }
            if (twice >= 0 && move >= 0) g = std::move(c);
        }
        CHECK(g != nullptr);
        if (g) {
            CHECK(g->playCard(twice) && g->phase() == Game::Phase::Roll);
            CHECK(!g->pressReturn() && g->phase() == Game::Phase::Roll && g->currentPlayer() == 0);
            CHECK(g->allowance() == 0 && !g->spinPending());               // no roll either
            CHECK(g->playCard(move) && g->hand(0)[size_t(move)] == Deck::kTaken); // Verdoppeln ended
        }
    }

    // Obstacle question (round 65, seg2:2404): a human with the clearing card is asked
    // (text 600, Yes / No, card picture); No keeps card and obstacle, Yes drives on.
    {
        std::unique_ptr<Game> g;
        int nails = -1;
        for (uint16_t seed = 1; seed < 20000 && !g; ++seed) {
            auto c = std::make_unique<Game>(board, towns, 1, 0, seed, 8, nullptr, nullptr, false);
            c->setRandomEvents(false);
            int n = -1, clear = -1;
            for (int s = 0; s < 8; ++s) {
                const int type = c->deck().typeOfSlot(c->hand(0)[size_t(s)]);
                if (type == 18 && n < 0) n = s;
                if (type == 38) clear = s;
            }
            if (n >= 0 && clear >= 0) { g = std::move(c); nails = n; }
        }
        CHECK(g != nullptr);
        if (g) {
            // Round 96 (seg3:225A): only directions with a link are available; the
            // line board links right only from the start field.
            const auto dirs = g->nailsDirections();
            const Field& start = board.fields[size_t(g->playerField(0))];
            for (size_t k = 0; k < 4; ++k) CHECK(dirs[k] == (start.next[k] != Field::kNone));
            for (int d = 1; d <= 4; ++d)
                if (!dirs[size_t(d - 1)]) CHECK(!g->playCard(nails, d)); // refused like seg3:1FF7
            CHECK(g->playCard(nails, 2) && g->obstacles().count() == 1);
            g->takeNotices();
            int asked = 0;
            for (int guard = 0; guard < 200 && g->phase() != Game::Phase::Arrived && !asked; ++guard) {
                if (g->phase() == Game::Phase::Roll) g->roll();
                else if (!g->step(Direction::Right) && g->obstacleQuestion().card >= 0) asked = 1;
            }
            CHECK(asked && g->obstacleQuestion().card == 38 && g->obstacleQuestion().direction == Direction::Right);
            const auto notices = g->takeNotices();
            CHECK(!notices.empty() && notices.back().text == 600 && notices.back().buttons == 4
                  && notices.back().cardPicture == 38);
            const int field = g->playerField(0), cards = g->handCount(0);
            CHECK(!g->step(Direction::Right));                       // waits for the answer
            CHECK(!g->answerObstacle(false) && g->obstacleQuestion().card < 0);
            CHECK(g->obstacles().count() == 1 && g->handCount(0) == cards && g->playerField(0) == field);
            // Declined, the vehicle stands in front of the nails (seg2:2246); only the way
            // back is taken (seg2:2189), and driving there again asks again.
            CHECK(g->stoppedAtBarrier() && !g->step(Direction::Right) && g->obstacleQuestion().card < 0);
            CHECK(g->step(Direction::Left) && !g->stoppedAtBarrier() && g->playerField(0) == field);
            CHECK(!g->step(Direction::Right) && g->obstacleQuestion().card == 38); // asked again
            CHECK(g->answerObstacle(true) && g->obstacles().count() == 0 && g->handCount(0) == cards - 1);
            CHECK(g->playerField(0) != field);
        }
    }

    // Punch (20): the other player on the same field is pushed four fields against
    // the puncher's driving direction (initially right -> pushed left).
    if (auto g = gameWithCard(board, towns, 2, 0, 20, slot)) {
        CHECK(g->playCard(slot) && g->playerField(1) == 9);
        CHECK(g->currentPlayer() == 1);               // the turn ended
    } else CHECK(false);

    // Konferenz (21): everybody comes to the player's field.
    if (auto g = gameWithCard(board, towns, 2, 1, 21, slot)) {
        CHECK(g->roll());
        while (g->phase() == Game::Phase::Move) g->step(Direction::Right);
        CHECK(g->endTurn() && g->currentPlayer() == 1 && g->playerField(0) != 0);
        CHECK(g->playCard(slot) && g->playerField(0) == g->playerField(1) && g->playerField(1) == 0);
    } else CHECK(false);
    // seg3:307C-3096: Konferenz also copies the frame pointer +0x20, i.e. the facing
    // a later Punch reads (player 0 drove left, player 1 still faces right).
    if (auto g = gameWithCard(board, towns, 2, 1, 21, slot)) {
        CHECK(g->roll());
        while (g->phase() == Game::Phase::Move) g->step(Direction::Left);
        CHECK(g->facing(0) == 4 && g->facing(1) == 2);
        CHECK(g->endTurn() && g->currentPlayer() == 1);
        CHECK(g->playCard(slot) && g->facing(0) == 2);
    } else CHECK(false);

    // Flugzeug (27): fly to Rom, the destination of the last stage -> game over.
    if (auto g = gameWithCard(board, towns, 1, 0, 27, slot)) {
        CHECK(g->fieldOfTown(1) == 12 && g->fieldOfTown(5) == 4 && g->fieldOfTown(20) == -1);
        CHECK(!g->playCard(slot, 99));
        CHECK(g->playCard(slot, 1) && g->playerField(0) == 12 && g->phase() == Game::Phase::GameOver);
    } else CHECK(false);
    // seg3:3361: the field action belongs to the Return posted after the flight. With a
    // game window (setArrivalConfirm) the card leaves it pending: the player stands in the
    // town, the cash is unchanged until pressReturn; the random draws and the result are
    // those of the windowless path (arrival at once).
    {
        int s1 = -1, s2 = -1;
        auto a = gameWithCard(board, towns, 1, 0, 27, s1);
        auto b = gameWithCard(board, towns, 1, 0, 27, s2);
        if (a && b && s1 == s2) {
            b->setArrivalConfirm(true);
            const double cash = b->cash(0);
            CHECK(a->playCard(s1, 1) && !a->flightReturnPending());
            CHECK(b->playCard(s2, 1) && b->flightReturnPending());
            CHECK(b->playerField(0) == 12 && b->phase() == Game::Phase::Move && b->cash(0) == cash);
            CHECK(b->carryEvent().serial == a->carryEvent().serial && b->carryEvent().to == a->carryEvent().to);
            CHECK(b->pressReturn(true) && !b->flightReturnPending());
            CHECK(b->phase() == Game::Phase::GameOver && b->cash(0) == a->cash(0));
            CHECK(b->sessionRandom().state() == a->sessionRandom().state());
        } else CHECK(false);
    }

    // Verdoppeln (40): the next card stays in the hand.
    if (auto g = gameWithCard(board, towns, 1, 0, 40, slot)) {
        int move = -1;
        for (int s = 0; s < 8; ++s)
            if (s != slot && cardKind(g->deck().typeOfSlot(g->hand(0)[size_t(s)])) == CardKind::Movement) move = s;
        if (move >= 0) {
            CHECK(g->playCard(slot) && g->hand(0)[size_t(slot)] == Deck::kTaken);
            const uint8_t kept = g->hand(0)[size_t(move)];
            CHECK(g->playCard(move) && g->hand(0)[size_t(move)] == kept && g->phase() == Game::Phase::Move);
        }
    } else CHECK(false);

    // Erdbeben (17): the turn ends; no town properties are owned here.
    if (auto g = gameWithCard(board, towns, 2, 0, 17, slot)) {
        CHECK(g->playCard(slot) && g->currentPlayer() == 1);
    } else CHECK(false);

    // Blocked cards (Blockieren, bit 0x08): only seg2:0B08 tests the bit, called from the
    // turn menu's Karte einsetzen (seg4:0934). The town dialog's Karte opens the card window
    // directly (seg1:54C1 -> seg3:0887(1)) and the dispatch seg3:0E11 does not test it: a
    // property card still plays there, without text 1020 and without its random draw.
    if (auto g = gameWithCard(board, towns, 2, 0, 2, slot)) {
        CHECK(setFlags0(*g, kFlagCardsBlocked));
        driveRight(*g);
        CHECK(g->phase() == Game::Phase::Arrived && g->townAt(g->playerField(0)) >= 2);
        g->takeNotices();
        const uint32_t before = g->sessionRandom().state();
        CHECK(g->playCard(slot) && g->propertyMode() == 3);
        CHECK(g->takeNotices().empty() && g->sessionRandom().state() == before);
        CHECK(!g->openCardWindow()); // the turn menu's path still refuses (text 1020)
    } else CHECK(false);
    // Kaufen (2): only from the town dialog; buys for 75 %, one mode at a time,
    // reset when the turn ends.
    if (auto g = gameWithCard(board, towns, 2, 0, 2, slot)) {
        CHECK(!g->playCard(slot));                    // category 1 not before spinning
        driveRight(*g);
        CHECK(g->phase() == Game::Phase::Arrived && g->townAt(g->playerField(0)) >= 2);
        const double before = g->cash(0);
        CHECK(g->playCard(slot) && g->propertyMode() == 3);
        const int town = g->townAt(g->playerField(0));
        auto rows = estateRows(*g, town, EstatesTab::Buy); // seg1:6A5F: free and cash >= 75 %
        CHECK(!rows.empty() && !rows[0].disabled && rows[0].price == 7500);
        CHECK(g->buyProperty(0) && g->cash(0) == before - 7500);
        rows = estateRows(*g, town, EstatesTab::Sell);     // seg1:68C6: a card mode greys the tab
        CHECK(!rows.empty() && rows[0].disabled);
        CHECK(g->propertyMode() == 3);                // stays until the dialog closes
        CHECK(g->endTurn() && g->propertyMode() == 0xFF);
    } else CHECK(false);

    // The card window from the town dialog (mask 1): seg4:0AA8 sends the card to the
    // dispatcher seg3:0E11(slot + 0x78, 1), whose handler sets the mode (seg3:0EDB ->
    // seg3:134D). The game window routed it through the viewer's digit key, which in
    // phase Arrived bought property `slot` at full price and kept the card.
    if (auto g = gameWithCard(board, towns, 2, 0, 2, slot)) {
        const CardWindowChoice early = cardWindowChoice(*g, slot);
        CHECK(early.step == CardWindowChoice::Step::Play && early.target == -1);
        driveRight(*g);
        CHECK(g->phase() == Game::Phase::Arrived && g->townAt(g->playerField(0)) >= 2);
        const double before = g->cash(0);
        const CardWindowChoice choice = cardWindowChoice(*g, slot);
        CHECK(choice.step == CardWindowChoice::Step::Play && choice.target == -1);
        CHECK(g->playCard(slot, choice.target));
        CHECK(g->propertyMode() == 3 && g->cash(0) == before && g->hand(0)[size_t(slot)] == Deck::kTaken);
        CHECK(cardWindowChoice(*g, -1).step == CardWindowChoice::Step::None);
        CHECK(cardWindowChoice(*g, 8).step == CardWindowChoice::Step::None);
    } else CHECK(false);
    // A target card with two players needs no SELPLAYER: the other one is the target.
    if (auto g = gameWithCard(board, towns, 2, 0, 11, slot)) { // Schulden
        const CardWindowChoice choice = cardWindowChoice(*g, slot);
        CHECK(choice.step == CardWindowChoice::Step::Play && choice.target == 1);
    } else CHECK(false);

    // Verkaufen (1, round 151): seg1:68C6 greys every Verkaufen row while DS:3FC6 != 0xFF
    // and the Kaufen tab has no rule for mode 2 (seg1:6854..6BA6); the sale (seg1:55DB ->
    // 832A) does not look at the colour and pays x 1.5.
    if (auto g = gameWithCard(board, towns, 2, 0, 1, slot)) {
        driveRight(*g);
        const int town = g->townAt(g->playerField(0));
        CHECK(g->phase() == Game::Phase::Arrived && town >= 2 && g->buyProperty(0));
        CHECK(!estateRows(*g, town, EstatesTab::Sell)[0].disabled); // no card: own and not rented
        const double before = g->cash(0);
        CHECK(g->playCard(slot) && g->propertyMode() == 2);
        auto rows = estateRows(*g, town, EstatesTab::Sell);
        CHECK(rows.size() == 1 && rows[0].disabled && rows[0].price == 15000);
        rows = estateRows(*g, town, EstatesTab::Buy);
        CHECK(rows.size() == 1 && rows[0].disabled);
        CHECK(!estateRows(*g, town, EstatesTab::None)[0].disabled);
        CHECK(g->sellProperty(0) && g->cash(0) == before + 15000);
    } else CHECK(false);

    // Konto (10, round 151): with one active player seg3:15C9 returns at once: the card is
    // used (seg3:0E94), no text 11011, no nextPlayer, the turn goes on.
    if (auto g = gameWithCard(board, towns, 1, 0, 10, slot)) {
        g->takeNotices();
        const double before = g->cash(0);
        CHECK(g->playCard(slot) && g->hand(0)[size_t(slot)] == Deck::kTaken);
        bool text = false;
        for (const Notice& n : g->takeNotices()) text |= n.text == 11011;
        CHECK(!text && g->currentPlayer() == 0 && g->phase() == Game::Phase::Roll && g->cash(0) == before);
    } else CHECK(false);
    // With two players the accounts are averaged, text 11011, and the turn ends.
    if (auto g = gameWithCard(board, towns, 2, 0, 10, slot)) {
        g->takeNotices();
        CHECK(g->playCard(slot) && g->currentPlayer() == 1);
        bool text = false;
        for (const Notice& n : g->takeNotices()) text |= n.text == 11011;
        CHECK(text && g->cash(0) == g->cash(1));
    } else CHECK(false);

    // Nimm (6): takes another player's property, then the mode ends at once.
    // Seed search: player 2 holds Nimm and both first spins reach the same town.
    bool nimm = false;
    for (uint16_t seed = 1; seed < 5000 && !nimm; ++seed) {
        Game g(board, towns, 2, 0, seed, 8);
        g.setRandomEvents(false);
        int card = -1;
        for (int s = 0; s < 8; ++s) if (g.deck().typeOfSlot(g.hand(1)[size_t(s)]) == 6) card = s;
        if (card < 0) continue;
        driveRight(g);
        if (g.phase() != Game::Phase::Arrived || !g.buyProperty(0)) continue;
        const int field = g.playerField(0);
        g.endTurn();
        if (g.currentPlayer() != 1) continue;
        driveRight(g);
        if (g.phase() != Game::Phase::Arrived || g.playerField(1) != field) continue;
        nimm = true;
        CHECK(g.playCard(card) && g.propertyMode() == 7);
        CHECK(g.buyProperty(0) && g.propertyMode() == 0xFF);
        CHECK(g.economy().town(g.townAt(field)).entries[0].owner == 1);
    }
    CHECK(nimm);

    // Tschüss (19, seg3:28ED): the target lands on the first drawn field outside the
    // zoomed view of the canvas around it (seg2:47D2), then random(3) for the carrier's
    // corner (seg3:2A0A). London (0, 0): at 640 fields up to x = 16 touch the view of 13
    // cells, at 1024 up to x = 24 (21 cells).
    for (const int canvas : {640, 1024}) {
        if (auto g = gameWithCard(board, towns, 2, 0, 19, slot)) {
            CHECK(!g->setMapCanvas(700) && g->setMapCanvas(canvas) && g->mapCanvas() == canvas);
            MsRandom expect = g->sessionRandom();
            const int field = pickHiddenField(board, 0x4000, carryView(board.fields[0], canvas), expect);
            const int corner = expect.random(3);
            const int before = g->carryEvent().serial, from = g->playerField(1), turn = g->currentPlayer();
            CHECK(g->playCard(slot, 1) && g->currentPlayer() == 1);
            CHECK(g->playerField(1) == field && field >= (canvas == 640 ? 2 : 3));
            // The balloon's flight for the window (presentation only): the drawn corner.
            const Game::CarryEvent& e = g->carryEvent();
            CHECK(e.serial == before + 1 && e.player == 1 && e.turn == turn && e.from == from && e.to == field
                  && e.corner == corner && corner >= 0 && corner <= 3);
            expect.rand(); // the player change that follows draws once
            CHECK(g->sessionRandom().state() == expect.state());
        } else CHECK(false);
    }

    // Card field (kind 5): every field between London and Rom is a card shop.
    {
        Board shop = board;
        for (int i = 1; i < 12; ++i) shop.fields[size_t(i)].kind = 5;
        Game g(shop, towns, 1, 0, 3, 3, nullptr, nullptr, false);
        g.setRandomEvents(false);
        CHECK(!g.atCardField() && !g.buyCard(9));
        driveRight(g);
        CHECK(g.atCardField() && g.cardOffers().size() == size_t(kCardTypes));
        const int before = g.handCount(0);
        const double cash = g.cash(0);
        CHECK(g.buyCard(29) && g.handCount(0) == before + 1 && g.cash(0) == cash - 10000); // 1 Feld
        int slot = -1;
        for (int s = 0; s < 8; ++s) if (g.deck().typeOfSlot(g.hand(0)[size_t(s)]) == 29) slot = s;
        const int remaining = g.deck().remaining();
        CHECK(slot >= 0 && g.sellCard(slot) && g.cash(0) == cash - 5000);
        CHECK(g.deck().remaining() == remaining + 1 && g.handCount(0) == before);
        CHECK(!g.buyCard(4) && g.cash(0) == cash - 5000); // Platin costs 500,000 > cash
    }

    // Yellow field with a full hand: discard first, then the card follows.
    {
        Board yb = board;
        for (int i = 1; i < 12; ++i) yb.fields[size_t(i)].kind = 3;
        Game g(yb, towns, 1, 0, 5, 8, nullptr, nullptr, false);
        g.setRandomEvents(false);
        CHECK(g.handCount(0) == 8);
        driveRight(g);
        CHECK(g.yellowCardPending() && !g.endTurn());
        const uint8_t dropped = g.hand(0)[2];
        CHECK(g.discardForCard(2) && !g.yellowCardPending() && g.handCount(0) == 8);
        CHECK(g.hand(0)[2] != dropped && g.endTurn());
    }

    // Risiko (26): press while lit doubles, in the dark loses everything, stop keeps.
    if (auto g = gameWithCard(board, towns, 2, 0, 26, slot)) {
        CHECK(g->playCard(slot) && g->phase() == Game::Phase::Risiko);
        const int steps = g->risiko().steps;
        CHECK(steps >= 1 && steps <= 6 && g->risiko().level == 2 && g->risiko().light == 2);
        CHECK(g->risikoTickMs() == 250); // the level's first pause (400 - 150) / 10 (seg7:6888)
        // The creation paint (seg7:6829, DS:9CA0 = 0) drew no frame; nothing repaints before
        // the first toggle, so level 2's first wait shows it.
        CHECK(g->risiko().shownLight == Game::RisikoState::kUnpainted && g->risiko().shownButton == 0);
        // The key only sets DS:A29E (seg7:6C0D): nothing is scored before the wait ends.
        CHECK(g->risikoPress() && g->risiko().pending == 1 && g->risiko().steps == steps);
        CHECK(g->risiko().shownButton == 0); // 6C0D does not repaint: the press is not drawn yet
        CHECK(!g->risikoStop() && !g->risikoPress()); // ignored while a flag is set
        CHECK(g->risikoTick() && g->risiko().steps == 2 * steps && g->risiko().level == 3); // seg7:68C5
        CHECK(g->risikoPressButton() == 1 && g->risikoPressLight() == 2);
        // seg7:69B9 / the blink's last step: CHANCE pressed with the light it met, kept through
        // level 3's first wait (seg7:6874 clears the flags without a repaint).
        CHECK(g->risiko().shownButton == 1 && g->risiko().shownLight == 2 && g->risiko().light == 3);
        CHECK(g->risikoTickMs() == 170); // level 3's first pause (400 - 225) / 10 = 17
        g->takeSounds();
        CHECK(g->risikoTick() && g->risiko().light == 0);
        CHECK(g->risiko().shownButton == 0 && g->risiko().shownLight == 0); // seg7:6961
        CHECK(g->risikoTickMs() == 250); // then (475 - 225) / 10 (seg7:6984)
        { // seg7:6906: going dark plays 0x15 on channel 0 (going lit 0x16 on channel 1, 68EF)
            const auto s = g->takeSounds();
            CHECK(s.size() == 1 && s[0].channel == 0 && s[0].sound == 21);
        }
        g->takeNotices();
        g->takeSounds();
        CHECK(g->risikoPress() && g->phase() == Game::Phase::Risiko);
        CHECK(g->risikoTick() && g->phase() == Game::Phase::Roll && g->currentPlayer() == 1); // lost
        bool dark = false, darkSound = false; // text 41002, sound 0x17 on channel 2 (seg7:6A4F)
        // seg7:6B26 shows 41002 before nextPlayer (seg7:6BC2): DS:94E2 is still player 0.
        for (const Notice& n : g->takeNotices())
            if (n.text == 41002) dark = n.candidate == 0 && n.started == 0;
        for (const SoundCue& c : g->takeSounds()) darkSound |= c.channel == 2 && c.sound == 23;
        CHECK(dark && darkSound);
    } else CHECK(false);
    if (auto g = gameWithCard(board, towns, 2, 0, 26, slot)) {
        CHECK(g->playCard(slot));
        const int steps = g->risiko().steps;
        CHECK(g->risikoPress() && g->risikoTick() && g->risikoTick() && g->risikoTick()); // level 3, lit again
        CHECK(g->risiko().light == 3 && g->risikoPress() && g->risikoTick() && g->risiko().steps == 3 * steps);
        // A press queued during the blink reaches the window at level 4's first-wait pump
        // (seg7:68A8 -> 6C0D) and is noticed after that wait with the level's light, lit.
        CHECK(g->risiko().level == 4 && g->risiko().firstWait && g->risikoTickMs() == 100);
        CHECK(g->risikoPress() && g->risikoTick() && g->phase() == Game::Phase::Move);
        CHECK(g->risikoPressLight() == 4 && g->allowance() == 4 * steps); // 41003: all won
    } else CHECK(false);
    if (auto g = gameWithCard(board, towns, 2, 0, 26, slot)) {
        CHECK(g->playCard(slot));
        const int steps = g->risiko().steps;
        CHECK(g->risikoPress() && g->risikoTick() && g->risikoTick() && g->risikoTick()); // level 3, lit again
        CHECK(g->risiko().light == 3 && g->risikoPress() && g->risikoTick() && g->risiko().steps == 3 * steps);
        g->takeNotices();
        // STOP is noticed only when the running wait ends (seg7:6984-69B6 -> 68C5): no
        // text before, then 41001 with the light unchanged (no toggle, seg7:69B9).
        const int light = g->risiko().light;
        CHECK(g->risikoStop() && g->phase() == Game::Phase::Risiko && g->takeNotices().empty());
        CHECK(g->risikoTick() && g->phase() == Game::Phase::Move && g->allowance() == 3 * steps);
        CHECK(g->risikoPressButton() == 2 && g->risikoPressLight() == light);
        const auto notices = g->takeNotices();
        CHECK(!notices.empty() && notices.back().text == 41001);
    } else CHECK(false);
    if (auto g = gameWithCard(board, towns, 2, 0, 26, slot)) {
        // The views' loop (RisikoTicker, PlayView::update and the game window): the level's
        // first pause (seg7:6888), then (475 - 75 * level) / 10 for every later wait
        // (seg7:6984-69B0), also right after the first toggle; a scored press starts the next
        // level with its first pause again.
        CHECK(g->playCard(slot));
        RisikoTicker ticker;
        std::vector<uint32_t> at;
        for (uint32_t now = 0; now <= 1400 && g->phase() == Game::Phase::Risiko; now += 5) {
            if (now == 600) CHECK(g->risiko().light == 2 && g->risikoPress()); // lit since 570
            if (ticker.update(*g, now, [&] { return g->risikoTick(); })) at.push_back(now);
        }
        CHECK(at.size() == 5 && g->risiko().level == 3);
        if (at.size() == 5) {
            CHECK(at[0] == 250);        // (400 - 150) / 10 = 25 units
            CHECK(at[1] == 250 + 320);  // (475 - 150) / 10 = 32, not the first pause again
            CHECK(at[2] == 570 + 320);  // the press is scored: level 3
            CHECK(at[3] == 890 + 170);  // (400 - 225) / 10 = 17
            CHECK(at[4] == 1060 + 250); // (475 - 225) / 10 = 25
        }
    } else CHECK(false);
    if (auto g = gameWithCard(board, towns, 2, 0, 26, slot)) {
        CHECK(g->playCard(slot));
        CHECK(g->setComputer(0, true) && !g->risikoPress());                   // only the computer presses
        int ticks = 0, noticed = 0;
        while (g->phase() == Game::Phase::Risiko && ticks < 1000) {
            const bool pending = g->risiko().pending == 1;
            const Game::RisikoState before = g->risiko();
            const int serial = g->risikoPressSerial();
            g->risikoTick();
            ++ticks;
            // seg7:6957 sets DS:A29E before the repaint 6961-6974: drawn at once, with the
            // new light; the press waits for the end of the wait (68C5).
            if (!pending && g->risiko().pending == 1)
                CHECK(g->risiko().shownButton == 1 && g->risiko().shownLight == g->risiko().light);
            // seg7:6957 only sets DS:A29E; the next tick scores with the light the press met.
            CHECK(pending == (g->risikoPressSerial() != serial));
            if (pending) {
                ++noticed;
                CHECK(g->risikoPressLight() == before.light && g->risikoPressButton() == 1);
            }
        }
        CHECK(g->phase() != Game::Phase::Risiko && ticks > 8 && noticed > 0);
    } else CHECK(false);

    // The slot machine presentation sees the reels of every spin (lastReels, spinSerial).
    {
        Game g(board, towns, 1, 0, 9, 1, nullptr, nullptr, false);
        const int serial = g.spinSerial();
        CHECK(g.roll() && g.spinSerial() == serial + 1 && g.lastReels().size() == 1);
        CHECK(g.lastReels()[0] == g.allowance() && g.allowance() >= 1 && g.allowance() <= 6);
    }

    // Town dialog rows (round 30): price, income = value * 0.001 * rate, yield = rate * 1.2;
    // in the Kaufen tab only affordable free entries are enabled.
    {
        std::vector<Town> t2 = towns;
        t2[2].entries[0].words[0] = 4;
        t2[2].entries[1].name = "Schloss";
        t2[2].entries[1].value = 900000; // more than the starting cash
        Game g(board, t2, 1, 0, 1, 1, nullptr, nullptr, false);
        auto rows = estateRows(g, 2, EstatesTab::None);
        CHECK(rows.size() == 2 && rows[0].name == "Haus" && rows[0].price == 10000 && rows[0].owner == -1);
        CHECK(rows[0].income == 10000 * 0.001 * 4 && rows[0].yieldPercent > 4.79 && rows[0].yieldPercent < 4.81);
        CHECK(!rows[0].disabled && !rows[1].disabled);
        rows = estateRows(g, 2, EstatesTab::Buy);
        CHECK(!rows[0].disabled && rows[1].disabled);
        rows = estateRows(g, 2, EstatesTab::Sell); // nothing owned
        CHECK(rows[0].disabled && rows[1].disabled);
        CHECK(estateRows(g, 99, EstatesTab::None).empty());
    }

    // Investments need an offer.
    Game plain(board, towns, 1, 0, 1);
    CHECK(plain.investmentOffer() == EventKind::None && !plain.invest(1000));

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("game_cards_test: OK");
    return failures != 0;
}
