// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network client; no SDL): a client's window pulls a computer's window steps
// forward to the host's count (docs/architecture.md, "Network game equal to hotseat").
//
// The host's window makes a computer's window operations (town plan seg1:49D4, card shop
// seg3:4266, forced sale seg1:50D1, card press seg3:4161 with the target choice) on its own
// clock and counts them (ShowState::computerOps). A client makes each only once the host has
// made it; when it is behind (a slower window, its own Escape menu, a window it showed later)
// it makes every step the host has already made at once, each on the window state the step
// before left, instead of one per frame.
#pragma once
#include <cstdint>

namespace dtvr {

// Calls `pass` (one pass over the computer's replays: at most one step each, counted in
// `done`) while `done` is behind `host`. A pass may make no step yet and only start a
// replay whose window has just been shown, so the loop ends after two passes in a row
// without a step (the remaining steps wait for a window this client has not shown), and
// after `limit` passes at most. `mayRun` is asked before every pass (a window that must
// come first, such as the computer's ONFIELD, stops the catch-up). Returns the steps made.
template <class MayRun, class Pass>
uint32_t catchUpComputerOps(const uint32_t& done, uint32_t host, MayRun mayRun, Pass pass, int limit = 256) {
    const uint32_t start = done;
    int idle = 0;
    for (int i = 0; i < limit && done < host && idle < 2 && mayRun(); ++i) {
        const uint32_t before = done;
        pass();
        idle = done == before ? idle + 1 : 0;
    }
    return done - start;
}

} // namespace dtvr
