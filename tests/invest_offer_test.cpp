// SPDX-License-Identifier: GPL-3.0-only
// The investment offer's keys (seg8:73AB) and Return (seg8:726E), round invest-window.
#include "invest_offer.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    using Key = InvestOffer::Key;
    InvestOffer o;
    o.reset(12500);
    CHECK(o.choice == 0 && !o.asking && o.amount == 10000); // seg8:75E2-75F9
    // Left / Right choose with Plopp02.
    auto r = o.key(Key::Right);
    CHECK(o.choice == 1 && r.sound == 2 && !r.done);
    r = o.key(Key::Left);
    CHECK(o.choice == 0 && r.sound == 2);
    // Up / Down change the amount in steps of 1,000 also before Ja; at the limits Zaehler2.
    r = o.key(Key::Up);
    CHECK(o.amount == 11000 && r.sound == -1);
    r = o.key(Key::Up);
    CHECK(o.amount == 12000);
    r = o.key(Key::Up); // 13,000 > 12,500
    CHECK(o.amount == 12000 && r.sound == 7);
    for (int i = 0; i < 11; ++i) o.key(Key::Down);
    CHECK(o.amount == 1000);
    r = o.key(Key::Down); // 0 is not > 0
    CHECK(o.amount == 1000 && r.sound == 7);
    // Return with Ja asks for the amount, with Ja again invests.
    r = o.key(Key::Return);
    CHECK(o.asking && !r.done && r.sound == 2);
    r = o.key(Key::Return);
    CHECK(r.done && r.amount == 1000 && r.sound == 2);
    // Nein declines at either stage with Zaehler2; Escape and Backspace too.
    o.reset(20000);
    o.key(Key::Right);
    r = o.key(Key::Return);
    CHECK(r.done && r.amount == 0 && r.sound == 7);
    o.reset(20000);
    o.key(Key::Return);
    o.key(Key::Right);
    r = o.confirm(); // a click on Nein posts Return
    CHECK(r.done && r.amount == 0 && r.sound == 7);
    o.reset(20000);
    r = o.key(Key::Escape);
    CHECK(r.done && r.amount == 0 && r.sound == 7);
    o.reset(20000);
    r = o.key(Key::Back);
    CHECK(r.done && r.amount == 0 && r.sound == 7);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
