// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "game.hpp"
#include "risiko_ticker.hpp"

#include <SDL.h>

#include <memory>
#include <ostream>
#include <string>

namespace dtvr {

// SDL presentation and keyboard input for the hotseat game (--play). The game
// rules stay in Game; this class only maps keys to commands and draws state.
class PlayView {
public:
    PlayView(const Board& board, const std::vector<Town>& towns, std::unique_ptr<WorldMap> map,
             std::unique_ptr<TileProperties> props, const std::array<uint8_t, kPlayerSlots>& slots, int rounds,
             uint16_t seed);

    Game& game() { return *game_; }
    // A new game with these slots (status 0 / 1 human / 2 computer) and names, handed
    // over into the existing Game object (save codec), so references stay valid.
    // `rounds` > 0 replaces the stage count (window TEMP, DS:A104 / A106).
    // A new game continues the running game's generator (seg1:02A9 seeds only once).
    bool newGame(const std::array<uint8_t, kPlayerSlots>& slots, const std::array<std::string, kPlayerSlots>& names,
                 std::string& error, int rounds = 0);
    std::string title() const;
    // Messages of the last command, the town's properties after arriving and the hand.
    void printLog(std::ostream& out) const;
    // Returns true when the key belongs to the game (W, Enter, T, I, N, B, PgUp/PgDn,
    // digits, arrows).
    bool handleKey(SDL_Keycode key, Uint16 mod);
    // Timed game steps (Risiko light) and computer turns; true when the state changed.
    // `stepwise`: one stage of a computer turn per call (the game window drives the
    // computer's car field by field), otherwise the whole turn at once.
    bool update(Uint32 now, bool stepwise = false);
    // The Risiko lights wait (the blink after a press, seg7:6A79) until `until`.
    void holdRisiko(Uint32 until) { risikoHold_ = until; ticker_.reset(); }
    // Origin, destination, obstacles, Dr. Drago and the players on the world view.
    void draw(SDL_Renderer* renderer, float x, float y, float zoom) const;

private:
    const Board& board_;
    const std::vector<Town>& towns_;
    std::unique_ptr<WorldMap> map_;           // kept alive for the game (barriers, robbers)
    std::unique_ptr<TileProperties> props_;
    std::unique_ptr<Game> game_;
    int rounds_ = 0;
    int cardTarget_ = -1;                     // T: target player with three or more players
    int pendingNails_ = -1;                   // hand slot waiting for a direction key
    int offerCursor_ = 0;                     // card field: selected offer (PgUp / PgDn)
    RisikoTicker ticker_;                     // Risiko: time of the next light change
    Uint32 risikoHold_ = 0;                   // Risiko: lights wait for the blink
};

} // namespace dtvr
