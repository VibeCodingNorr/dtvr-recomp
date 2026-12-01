// SPDX-License-Identifier: GPL-3.0-only
// The computer's waits in the windows (src/computer_replay.hpp): seg6:0F60 / 0EDE in game
// passes, the pause factor, DS:16 and the step cursor.
#include "computer_replay.hpp"
#include "presentation_clock.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    ReplayTiming t;
    // seg6:0F60: n >> 5 passes, no pause factor.
    CHECK(replayPasses(passWait(1000), t) == 31 && replayMs(passWait(1000), t) == 620);
    CHECK(replayPasses(passWait(1500), t) == 46); // seg3:41E2: the card window press
    CHECK(replayPasses(passWait(31), t) == 0 && replayPasses(passWait(0), t) == 0);
    t.pauseFactor = 3.0;
    CHECK(replayPasses(passWait(1000), t) == 31);
    // seg6:0EDE: n x factor, truncated, then >> 5.
    CHECK(replayPasses(pausedWait(1500), t) == 140); // 4500 >> 5
    t.pauseFactor = 1.5;
    CHECK(replayPasses(pausedWait(250), t) == 11);  // 375 >> 5 (seg1:4B6D row step)
    t.pauseFactor = 1.0;
    CHECK(replayPasses(pausedWait(250), t) == 7);
    // DS:16: both return at once (seg6:0F20 / 0F74).
    t.demoEnding = true;
    CHECK(replayPasses(passWait(1000), t) == 0 && replayPasses(pausedWait(1000), t) == 0);
    t.demoEnding = false;
    // ONFIELD of a computer: two state passes and seg6:1532's 0F60(1000).
    CHECK(computerFirstCommandMs(t) == 660);
    t.demoEnding = true;
    CHECK(computerFirstCommandMs(t) == 40);
    t.demoEnding = false;
    // Computerzüge divides (user decision 2026-12-01; the game window passes its setting).
    t.tempo = 2;
    CHECK(replayMs(passWait(1000), t) == 310);
    t.tempo = 1;

    // Steps wait from the previous step.
    ReplayCursor c;
    c.start({{passWait(0), 7}, {passWait(1000), 8}, {pausedWait(64), 9}}, t, 1000);
    CHECK(c.active() && c.take(1000) == 7);
    CHECK(c.take(1619) == -1 && c.take(1620) == 8);
    CHECK(c.take(1659) == -1 && c.take(1660) == 9 && !c.active() && c.take(5000) == -1);

    // Recomp: the game window's replay clock stands still while the Escape menu is open
    // (GameWindow::replayClock_), so a wait does not fire at once when it closes.
    PresentationClock clock;
    clock.update(10000);
    ReplayCursor waiting;
    waiting.start({{passWait(1500), 1}}, t, clock.now()); // 920 ms
    clock.setPaused(true, 10500);                        // the menu opens after 500 ms
    clock.update(30000);
    CHECK(waiting.take(clock.now()) == -1);
    clock.setPaused(false, 30000);
    clock.update(30419);
    CHECK(waiting.take(clock.now()) == -1); // 919 ms of game time
    clock.update(30420);
    CHECK(waiting.take(clock.now()) == 1);

    // A message during an executor (seg1:49D4 / seg3:4266 / seg1:50D1) holds the clock: the
    // executor's next wait starts after it has closed (modal inside the SendMessage).
    CHECK(replayClockStands(true, false, false) && replayClockStands(false, true, true));
    CHECK(!replayClockStands(false, true, false) && !replayClockStands(false, false, true));
    {
        PresentationClock c;
        c.update(0);
        ReplayCursor step;
        step.start({{passWait(500), 1}}, t, c.now()); // 300 ms after the key
        c.setPaused(replayClockStands(false, true, true), 0); // its message opens at once
        c.update(4000);
        c.setPaused(replayClockStands(false, false, true), 4000); // closed after 4 s
        c.update(4299);
        CHECK(step.take(c.now()) == -1);
        c.update(4300);
        CHECK(step.take(c.now()) == 1);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("computer-replay-test: OK");
    return failures ? 1 : 0;
}
