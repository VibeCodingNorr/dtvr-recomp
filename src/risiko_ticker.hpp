// SPDX-License-Identifier: GPL-3.0-only
// The timing of the Risiko light loop (seg7:674D) for the views that run it (no SDL):
// PlayView::update in the terminal mode and, through it, the game window.
#pragma once

#include "game.hpp"

#include <cstdint>

namespace dtvr {

// A level starts with its first pause (seg7:6888, (400 - 75 * level) / 10 units), every
// later wait of the level is (475 - 75 * level) / 10 units (seg7:6984-69B0). The next wait
// is read after the tick: risikoTick clears RisikoState::firstWait, and a press it scores
// starts the next level, whose first pause then follows.
class RisikoTicker {
public:
    void reset() { next_ = 0; armed_ = false; }
    // Runs the tick once its wait has passed; true when it did. `tick` makes the call
    // (Game::risikoTick, through the host's clock in the views).
    template <class Tick>
    bool update(const Game& g, uint32_t now, Tick&& tick) {
        if (!armed_) {
            next_ = now + uint32_t(g.risikoTickMs());
            armed_ = true;
        }
        if (int32_t(now - next_) < 0) return false;
        const bool ticked = tick();
        next_ = now + uint32_t(g.risikoTickMs());
        return ticked;
    }

private:
    uint32_t next_ = 0;
    bool armed_ = false;
};

} // namespace dtvr
