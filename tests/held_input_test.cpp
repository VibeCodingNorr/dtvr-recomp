// SPDX-License-Identifier: GPL-3.0-only
// src/held_input.hpp: input of the CHANCE blink (seg7:6A76-6ABB, no message pump) stays
// queued in its order and reaches the windows at the next pump.
#include "held_input.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    HeldInput<int> input;
    CHECK(!input.waiting());             // nothing would be queued
    CHECK(!input.offer(1));              // no hold: handled at once
    CHECK(input.release().empty());
    input.hold(true);                    // the blink runs
    CHECK(input.waiting());              // a network window keeps it before sharing it (its owner: at the pump)
    CHECK(input.offer(2) && input.offer(3) && input.offer(4)); // key, auto-repeat, click
    CHECK(input.release().empty());      // nothing reaches a window during the blink
    CHECK(input.offer(5));
    input.hold(false);                   // the next pump (seg7:68A8 or seg6:0FB4)
    CHECK(input.waiting());              // older input still queued
    CHECK(input.offer(6));               // behind the older input, not before it
    const auto queued = input.release();
    CHECK(queued.size() == 5 && queued[0] == 2 && queued[1] == 3 && queued[2] == 4 && queued[3] == 5
          && queued[4] == 6);
    CHECK(!input.waiting() && !input.offer(7) && input.release().empty());
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
