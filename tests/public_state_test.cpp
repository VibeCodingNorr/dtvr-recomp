// SPDX-License-Identifier: GPL-3.0-only
// Tests of the viewer's redacted state (src/public_state.hpp, stage A5): own hand only,
// other hands as counts, no generator, no countdowns, the obstacle question for every viewer
// (protocol 28), and the views (TableState) reading a PublicState as they read the Game.
#include "authority.hpp"
#include "card_window_choice.hpp"
#include "estates.hpp"
#include "panel.hpp"
#include "public_state.hpp"
#include "stat_sheet.hpp"

#include <array>
#include <cstdio>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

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

// Everything a view can read through TableState, as text (hands as the viewer sees them).
std::string view(const TableState& s, int viewer) {
    std::ostringstream o;
    o << int(s.phase()) << ' ' << s.currentPlayer() << ' ' << s.calendar().month << ' ' << s.origin() << ' '
      << s.destination() << ' ' << s.allowance() << ' ' << s.stepsTaken() << ' ' << s.moveComplete() << ' '
      << s.routeMaskForDisplay() << ' ' << s.drago().holder << ' ' << s.drago().form << ' ' << s.propertyMode() << ' '
      << s.yellowCardPending() << ' ' << s.nailsInWater() << '\n';
    for (int p = 0; p < kPlayerSlots; ++p)
        o << s.players()[size_t(p)].status << ' ' << s.playerField(p) << ' ' << s.cash(p) << ' ' << s.playerName(p) << ' '
          << s.handCount(p) << '\n';
    for (uint16_t d : s.distanceTable()) o << d << ' ';
    for (int r : s.ranking()) o << r << ' ';
    for (const CardOffer& c : s.shopOffers()) o << c.type << ':' << c.position << ' ';
    if (viewer >= 0)
        for (uint8_t slot : s.hand(viewer)) o << int(slot) << '=' << s.cardTypeOfSlot(slot) << ' ';
    return o.str();
}

std::string sheet(const StatSheet& st) {
    std::ostringstream o;
    o << st.monthText;
    for (const StatRow& r : st.rows) o << ' ' << r.player << ' ' << r.income << ' ' << r.rent << ' ' << r.cash << ' ' << r.wealth;
    return o.str();
}

std::string rows(const std::vector<EstateRow>& rs) {
    std::ostringstream o;
    for (const EstateRow& r : rs)
        o << r.town << ' ' << r.entry << ' ' << r.owner << ' ' << r.name << ' ' << r.price << ' ' << r.income << ' '
          << r.disabled << ' ' << r.iconMarked << '\n';
    return o.str();
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    const std::array<uint8_t, kPlayerSlots> slots{1, 1, 2, 0, 0, 0, 0, 0};
    Game g(board, towns, slots, 20, 5);
    std::minstd_rand r(3);
    std::map<int, std::string> texts;
    int compared = 0;
    for (int i = 0; i < 1500 && g.phase() != Game::Phase::GameOver; ++i) {
        // Play on: computers by their stages, humans roll, drive right and end the turn.
        if (g.computerControls() || g.computerTurnRunning()) {
            if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
        } else if (g.phase() == Game::Phase::Roll) g.roll();
        else if (g.phase() == Game::Phase::Move) g.step(r() % 4 ? Direction::Right : Direction::Left);
        else if (g.yellowCardPending()) g.discardForCard(int(r() % 8));
        else if (g.obstacleQuestion().card >= 0) g.answerObstacle(true);
        else if (g.phase() == Game::Phase::Arrived) { if (r() % 3 == 0) g.buyProperty(int(r() % 4)); g.endTurn(); }
        g.takeNotices();
        if (i % 7) continue;
        for (int viewer = -1; viewer < 3; ++viewer) {
            const PublicState ps(g, viewer);
            ++compared;
            // Every hand as in the game, for every viewer (hands public, 2026-12-02).
            for (int p = 0; p < 3; ++p) {
                CHECK(ps.handCount(p) == g.handCount(p));
                for (size_t s = 0; s < 8; ++s) {
                    const uint8_t slot = g.hand(p)[s];
                    CHECK(ps.hand(p)[s] == slot);
                    if (slot != Deck::kTaken) CHECK(ps.cardTypeOfSlot(slot) == g.cardTypeOfSlot(slot));
                }
            }
            CHECK(ps.drago().countdown == 0 && ps.drago().holder == g.drago().holder);
            // The obstacle question for every viewer (protocol 28: the hotseat screen shows it).
            CHECK(ps.obstacleQuestion().card == g.obstacleQuestion().card
                  && ps.obstacleQuestion().direction == g.obstacleQuestion().direction);
            // The views read the same through TableState (except the hidden hands).
            CHECK(view(ps, viewer) == view(g, viewer)); // the hands shown are the viewer's own
            CHECK(sheet(statSheet(ps)) == sheet(statSheet(g)));
            const int town = g.townAt(g.playerField(g.currentPlayer()));
            if (town >= 0)
                for (EstatesTab tab : {EstatesTab::Buy, EstatesTab::Sell})
                    CHECK(rows(estateRows(ps, town, tab)) == rows(estateRows(g, town, tab)));
            for (int cat = 0; cat < 3; ++cat)
                CHECK(rows(statisticsRows(ps, 0, cat, 0)) == rows(statisticsRows(g, 0, cat, 0)));
            const PlayerInfo a = playerInfo(ps, board, towns, texts, -1), b = playerInfo(g, board, towns, texts, -1);
            CHECK(a.monthLine == b.monthLine && a.money == b.money && a.destination == b.destination
                  && a.distance == b.distance && a.steps == b.steps && a.fieldKind == b.fieldKind);
            if (viewer == g.currentPlayer())
                for (int s = 0; s < 8; ++s) {
                    const CardWindowChoice x = cardWindowChoice(ps, s), y = cardWindowChoice(g, s);
                    CHECK(x.step == y.step && x.target == y.target && x.candidates == y.candidates);
                }
        }
    }
    CHECK(compared > 100);
    // Everything but the viewer's hand equals the game's view; nothing depends on the generator.
    {
        Game a(board, towns, slots, 20, 9), b(board, towns, slots, 20, 9);
        for (int i = 0; i < 5; ++i) b.sessionRandom().rand(); // another generator state, same table
        for (int viewer = -1; viewer < 2; ++viewer) {
            CHECK(view(PublicState(a, viewer), viewer) == view(PublicState(b, viewer), viewer));
            CHECK(view(PublicState(a, viewer), viewer) == view(a, viewer)); // the hands shown are the viewer's
        }
    }
    // The event filter: since protocol 28 every message for all, the obstacle question (Yes / No)
    // too (only its owner's input answers it).
    {
        std::vector<Notice> all(3);
        all[0].text = 4011;
        all[1].text = 600;
        all[1].buttons = 4;
        all[2].text = 5500;
        CHECK(noticesFor(all, 1, 1).size() == 3);
        const std::vector<Notice> other = noticesFor(all, 0, 1);
        CHECK(other.size() == 3 && other[0].text == 4011 && other[1].text == 600 && other[2].text == 5500);
        CHECK(noticesFor(all, -1, 1).size() == 3);
        // The Weihnachten gift's card picture (seg3:126F) for everybody (hands public).
        all[0].cardPicture = 12;
        CHECK(noticesFor(all, 1, 1)[0].cardPicture == 12);
        CHECK(noticesFor(all, 0, 1)[0].cardPicture == 12 && noticesFor(all, -1, 1)[0].cardPicture == 12);
        // The owner is the actor when the message was made, not the player acting when it is sent:
        // made during player 2's turn, published after the change to player 3.
        all[0].actor = 2;
        all[1].actor = 2;
        CHECK(noticesFor(all, 2, 3).size() == 3 && noticesFor(all, 2, 3)[0].cardPicture == 12);
        CHECK(noticesFor(all, 3, 3).size() == 3 && noticesFor(all, 3, 3)[0].cardPicture == 12);
    }
    // The shop's offer: list indices, not deck positions (which would tell the next card).
    {
        Game a(board, towns, slots, 20, 9);
        const std::vector<CardOffer> real = cardShopOffers(a.deck());
        const std::vector<CardOffer> shown = PublicState(a, 0).shopOffers();
        CHECK(!real.empty() && shown.size() == real.size());
        bool anyDeckPosition = false;
        for (size_t i = 0; i < shown.size() && i < real.size(); ++i) {
            CHECK(shown[i].position == int(i) && shown[i].type == real[i].type);
            anyDeckPosition = anyDeckPosition || real[i].position != int(i);
        }
        CHECK(anyDeckPosition); // the test would see a leak
        CHECK(view(a, 0) == view(PublicState(a, 0), 0));
    }
    // Investments (seg8:6FBF) only in their investor's state.
    {
        const std::array<uint8_t, kPlayerSlots> two{1, 1, 0, 0, 0, 0, 0, 0};
        Game a(board, towns, two, 20, 4);
        a.setRandomEvents(false);
        a.triggerEvent(EventKind::Professor);
        const int investor = a.currentPlayer();
        CHECK(a.invest(2000));
        auto investments = [](const PublicState& s) {
            int n = 0;
            for (const Obstacle& o : s.obstacles().slots()) n += o.type == kProfessorInvestment;
            return n;
        };
        CHECK(investments(PublicState(a, investor)) == 1);
        CHECK(investments(PublicState(a, (investor + 1) % 2)) == 0 && investments(PublicState(a, -1)) == 0);
    }
    // The investment's result (seg8:65C0 prof.bmp) carries its picture when it is published:
    // a network game's tap copies the notice then (tester finding F2, round mp-net-parity).
    {
        const std::array<uint8_t, kPlayerSlots> two{1, 1, 0, 0, 0, 0, 0, 0};
        Game a(board, towns, two, 20, 4);
        a.setRandomEvents(false);
        std::vector<Notice> tapped;
        a.setNoticeTap([&](const Notice& n) { tapped.push_back(n); });
        a.triggerEvent(EventKind::Professor);
        CHECK(a.invest(2000));
        const auto result = [](const Notice& n) { return n.text >= 5341 && n.text < 5421; };
        bool seen = false;
        for (int i = 0; i < 400 && !seen; ++i) {
            if (a.phase() == Game::Phase::Roll) a.roll();
            else if (a.phase() == Game::Phase::Move && !a.step(Direction::Right)) a.pressReturn();
            else a.endTurn();
            for (const Notice& n : a.takeNotices()) {
                if (!result(n)) continue;
                seen = true;
                CHECK(n.picture == Notice::Picture::Professor);
            }
        }
        CHECK(seen);
        int published = 0;
        for (const Notice& n : tapped)
            if (result(n)) {
                CHECK(n.picture == Notice::Picture::Professor);
                ++published;
            }
        CHECK(published == 1);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
