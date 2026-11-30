// SPDX-License-Identifier: GPL-3.0-only
// Tests for the property economy recovered from rally.exe.
#include "economy.hpp"

#include <cstdio>
#include <stdexcept>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Two towns: town 0 with entries 0 (value 100000, factor 4) and 1 (value 20000,
// factor 2); town 1 with one entry (value 50000, factor 1).
static std::vector<Town> sampleTowns() {
    std::vector<Town> towns(2);
    towns[0].name = "London";
    towns[0].entries[0].name = "Cafe";   towns[0].entries[0].value = 100000; towns[0].entries[0].words[0] = 4;
    towns[0].entries[1].name = "Hotel";  towns[0].entries[1].value = 20000;  towns[0].entries[1].words[0] = 2;
    towns[1].name = "Rom";
    towns[1].entries[0].name = "Museum"; towns[1].entries[0].value = 50000;  towns[1].entries[0].words[0] = 1;
    return towns;
}

int main() {
    const auto towns = sampleTowns();
    bool threw = false;
    try { Economy e(towns, 0); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);

    Economy eco(towns, 3);
    CHECK(eco.money(0).cash == 30000.0);
    CHECK(eco.entryExists(0, 1) && !eco.entryExists(0, 2) && !eco.entryExists(5, 0) && !eco.entryExists(0, 10));
    CHECK(eco.price(0, 0, BuyMode::Normal) == 100000 && eco.price(0, 0, BuyMode::Discount75) == 75000);
    CHECK(eco.price(0, 0, BuyMode::Discount50) == 50000 && eco.price(0, 0, BuyMode::Discount10) == 10000);

    // Normal purchase needs enough cash; discount modes are cheaper.
    CHECK(!eco.buy(0, 0, 0, BuyMode::Normal));
    CHECK(eco.buy(0, 0, 1, BuyMode::Normal) && eco.money(0).cash == 10000);
    CHECK(!eco.buy(1, 0, 1, BuyMode::Normal));                    // already owned
    CHECK(eco.buy(0, 0, 0, BuyMode::Discount10) && eco.money(0).cash == 0);
    CHECK(eco.town(0).wholeOwner == 0);                           // all entries of town 0

    // Monthly income: value * 0.001 * factor, doubled for a whole town.
    eco.settleMonth();
    const double expected = (100000 * 0.001 * 4 + 20000 * 0.001 * 2) * 2.0;
    CHECK(eco.money(0).cash == expected && eco.money(0).monthlyIncome == expected);
    CHECK(eco.money(0).propertyValue == 120000);

    // Credit: no cash check, debt recorded.
    CHECK(eco.buy(1, 1, 0, BuyMode::Credit) && eco.money(1).cash == 30000 && eco.money(1).creditDebt == 50000);

    // Rent: player 2 rents player 0's hotel for 12 months; the whole-town bonus ends.
    CHECK(!eco.buy(2, 0, 2, BuyMode::Rent) && !eco.buy(0, 0, 1, BuyMode::Rent));
    CHECK(eco.buy(2, 0, 1, BuyMode::Rent));
    CHECK(eco.town(0).entries[1].owner == 2 && eco.town(0).entries[1].landlord == 0);
    CHECK(eco.town(0).entries[1].monthsLeft == 12 && eco.town(0).wholeOwner == kNoOwner);
    const double before = eco.money(2).cash;
    eco.settleMonth();
    CHECK(eco.money(2).cash == before + 20000 * 0.001 * 2);       // renter earns
    CHECK(eco.money(0).propertyValue == 120000);                  // landlord keeps the value
    for (int m = 0; m < 11; ++m) eco.settleMonth();
    CHECK(eco.town(0).entries[1].owner == 0 && eco.town(0).entries[1].landlord == kNoOwner);

    // Take over and buy from another player.
    CHECK(eco.buy(2, 1, 0, BuyMode::Take) && eco.town(1).entries[0].owner == 2);
    const double sellerBefore = eco.money(2).cash;
    eco.addMoney(1, 100000);
    CHECK(eco.buy(1, 1, 0, BuyMode::BuyFromPlayer));
    CHECK(eco.money(2).cash == sellerBefore + 50000 && eco.town(1).entries[0].owner == 1);
    CHECK(!eco.buy(1, 1, 0, BuyMode::BuyFromPlayer));             // own entry
    { // F6 (code review 2026-11-30): an owner beyond the players is refused, not paid
        Economy damaged(towns, 3);
        std::vector<TownState> states{damaged.town(0), damaged.town(1)};
        states[1].entries[0].owner = 9;
        std::vector<PlayerMoney> money{damaged.money(0), damaged.money(1), damaged.money(2)};
        CHECK(damaged.restore(states, money));
        damaged.addMoney(1, 100000);
        const double cash = damaged.money(1).cash;
        CHECK(!damaged.buy(1, 1, 0, BuyMode::BuyFromPlayer) && damaged.money(1).cash == cash);
    }
    // Round 147, seg1:806C -> 8176: with Abkaufen a free entry is a normal purchase at
    // its value; too little cash refuses it.
    {
        Economy free(towns, 2);
        const double start = free.money(0).cash;
        free.addMoney(0, 50000 - start - 1);
        CHECK(!free.buy(0, 1, 0, BuyMode::BuyFromPlayer) && free.town(1).entries[0].owner == kNoOwner);
        free.addMoney(0, 1);
        CHECK(free.buy(0, 1, 0, BuyMode::BuyFromPlayer) && free.town(1).entries[0].owner == 0);
        CHECK(free.money(0).cash == 0 && free.money(1).cash == start);
    }
    CHECK(!eco.buy(-1, 0, 0, BuyMode::Normal) && !eco.buy(3, 0, 0, BuyMode::Normal));

    // Selling: own, not rented entries; x1.5 with the card.
    Economy sale(towns, 2);
    sale.addMoney(0, 100000);
    CHECK(sale.buy(0, 0, 1, BuyMode::Normal));
    CHECK(!sale.sell(1, 0, 1, false) && !sale.sell(0, 0, 0, false));
    const double c0 = sale.money(0).cash;
    CHECK(sale.sell(0, 0, 1, true) && sale.money(0).cash == c0 + 30000 && sale.town(0).entries[1].owner == kNoOwner);
    CHECK(sale.buy(0, 0, 1, BuyMode::Normal) && sale.sell(0, 0, 1, false) && sale.money(0).cash == c0 + 30000);
    CHECK(sale.buy(1, 0, 1, BuyMode::Normal) && sale.buy(0, 0, 1, BuyMode::Rent));
    CHECK(!sale.sell(0, 0, 1, false) && !sale.sell(1, 0, 1, false)); // rented out

    // Credit charged at the year end, then cleared.
    Economy credit(towns, 2);
    CHECK(credit.buy(1, 1, 0, BuyMode::Credit));
    credit.chargeCredits({0, 1});
    CHECK(credit.money(1).cash == 30000 - 50000 && credit.money(1).creditDebt == 50000);
    credit.clearCredits();
    CHECK(credit.money(1).creditDebt == 0);

    // seg1:85F9 (round 149): only slots in play, values cleared in the player's own
    // pass, the year's rent (+0x66, truncated) and the worth of the year (+0x6A).
    {
        Economy y(towns, 3);
        y.addMoney(1, 200000);
        CHECK(y.buy(1, 0, 1, BuyMode::Normal));              // player 1 owns the hotel (20000)
        CHECK(y.buy(0, 0, 1, BuyMode::Rent));                // player 0 rents it: landlord 1 > tenant 0
        y.addMoney(2, 200000);
        CHECK(y.buy(2, 1, 0, BuyMode::Normal));              // player 2 owns the museum (50000)
        const double cash2 = y.money(2).cash;
        y.settleMonth({0, 1}, 0);                            // slot 2 not in play
        CHECK(y.money(2).cash == cash2 && y.money(2).yearRent == 0 && y.money(2).worth[0] == 0);
        // Player 0's pass adds the hotel to landlord 1, whose own pass clears it again.
        CHECK(y.money(1).propertyValue == 0 && y.money(0).propertyValue == 0);
        CHECK(y.money(0).yearRent == 40 && y.money(0).worth[0] == int32_t(y.money(0).cash));
        CHECK(y.money(1).worth[0] == int32_t(y.money(1).cash));
        y.settleMonth({0, 1}, 0);
        CHECK(y.money(0).yearRent == 80);
        // Year 300 is the last entry written (seg1:8A3B); in rally.exe it aliases the low
        // DWORD of +0x51A, the rebuild keeps it separate (docs/formats.md, the board).
        y.settleMonth({1, 2}, 300);
        CHECK(y.money(2).worth[300] == int32_t(y.money(2).cash + 50000) && y.money(2).yearRent == 100); // whole town: x2
        y.settleMonth({2}, 301);                             // seg1:8A3B: not written above 300
        CHECK(y.money(2).yearRent == 200);
        y.clearYearRent();                                   // seg1:8BC6
        CHECK(y.money(0).yearRent == 0 && y.money(2).yearRent == 0 && y.money(0).worth[0] != 0);
    }

    // Money cards.
    Economy cards(towns, 3);
    cards.addMoney(0, 60000);                                     // 90000, 30000, 30000
    CHECK(cards.balanceAccounts({0, 1, 2}) == 50000 && cards.money(1).cash == 50000);
    CHECK(cards.balanceAccounts({1}) == 50000);                   // one player: unchanged
    CHECK(cards.fiskus(2) == 5000 && cards.money(2).cash == 45000);
    CHECK(!cards.passDebt(0, 1));                                 // only with negative cash
    cards.addMoney(0, -80000);                                    // -30000
    CHECK(cards.passDebt(0, 1) && cards.money(0).cash == 0 && cards.money(1).cash == 20000);
    cards.zero(1);
    CHECK(cards.money(1).cash == 0);

    // The month's cash flow +0x4A (round R1): every change through seg2:59E6 / 5A47.
    {
        Economy f(towns, 3);
        CHECK(f.money(0).monthFlow == 0 && f.money(0).yearFlow == 0);
        f.addMoney(0, 1500);                                      // money field, reward (59E6)
        f.addMoney(0, -500);                                      // fine, card purchase (5A47)
        CHECK(f.money(0).cash == 31000 && f.money(0).monthFlow == 1000);
        CHECK(f.buy(0, 0, 1, BuyMode::Normal) && f.money(0).monthFlow == 1000 - 20000);  // seg1:82D0
        CHECK(f.buy(1, 0, 1, BuyMode::BuyFromPlayer));                                   // 8115 / 8150
        CHECK(f.money(0).monthFlow == 1000 && f.money(1).monthFlow == -20000);
        CHECK(f.buy(2, 1, 0, BuyMode::Credit) && f.money(2).monthFlow == 0);            // debt only
        CHECK(f.sell(1, 0, 1, true) && f.money(1).monthFlow == -20000 + 30000);         // 846A: x1.5
        f.setCash(2, 99999);                                      // direct write (seg2:63B3)
        CHECK(f.money(2).cash == 99999 && f.money(2).monthFlow == 0);
        // Settlement: the income is paid through 59E6 (seg1:88ED); +0x62 takes ftol(+0x4A).
        CHECK(f.buy(0, 0, 0, BuyMode::Discount10) && f.money(0).monthFlow == 1000 - 10000);
        f.settleMonth({0, 1, 2}, 0);
        const double income = 100000 * 0.001 * 4;                 // the Cafe, town 0 not whole
        CHECK(f.money(0).monthlyIncome == income && f.money(0).monthFlow == 1000 - 10000 + income);
        CHECK(f.money(0).yearFlow == int32_t(1000 - 10000 + income) && f.money(1).yearFlow == 10000);
        CHECK(f.money(2).monthFlow == 50000 * 0.001 * 2.0 && f.money(2).yearFlow == 100); // Rom on credit
        f.addMoney(0, 0.75);
        f.clearMonth();                                           // seg1:8CBA
        CHECK(f.money(0).monthFlow == 0 && f.money(0).monthlyIncome == 0 && f.money(0).cash == 31000 - 10000 + income + 0.75);
        f.addMoney(0, -100.9);
        f.settleMonth({0}, 0);                                   // ftol truncates towards 0
        CHECK(f.money(0).yearFlow == int32_t(1000 - 10000 + income) + int32_t(-100.9 + income));
        f.clearYearRent();                                        // seg1:8BC6 clears +0x62 too
        CHECK(f.money(0).yearFlow == 0 && f.money(1).yearFlow == 0);
        // Year end: the credit through 5A47 (seg1:8B2D).
        f.clearMonth();
        f.chargeCredits({2});
        CHECK(f.money(2).monthFlow == -50000);
        // Money cards: Fiskus 5A47 (seg3:159A), Konto the difference (seg3:16D1 / 1700),
        // Schulden 5A47 twice (seg3:1810 / 1839), Null 5A47(cash) (seg3:191F).
        Economy c(towns, 3);
        c.addMoney(0, 60000);                                     // 90000, 30000, 30000
        c.clearMonth();
        c.balanceAccounts({0, 1, 2});
        CHECK(c.money(0).monthFlow == -40000 && c.money(1).monthFlow == 20000 && c.money(2).monthFlow == 20000);
        c.clearMonth();
        CHECK(c.fiskus(2) == 5000 && c.money(2).monthFlow == -5000);
        c.addMoney(0, -80000);                                    // -30000, flow -80000
        CHECK(c.passDebt(0, 1) && c.money(0).monthFlow == -80000 + 30000 && c.money(1).monthFlow == -30000);
        c.zero(1);                                                // 20000 -> 0
        CHECK(c.money(1).monthFlow == -30000 - 20000 && c.money(1).cash == 0);
    }

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("economy_test: OK");
    return failures != 0;
}
