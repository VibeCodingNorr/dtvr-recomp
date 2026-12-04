// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "authority.hpp"
#include "game.hpp"
#include "host_clock.hpp"
#include "local_input.hpp"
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

    // Read the game here; players' input goes through input() (the authority, stage A2).
    // The mutable Game remains for the clock steps (stage A3), loading and set-up.
    Game& game() { return *game_; }
    const Board& board() const { return board_; }
    LocalInput& input() { return input_; }
    // The session's generator as srand left it (seg5:0029 -> seg1:028A: srand(time) at the
    // start-up). rally.exe's start-up neither shuffles (seg3:01AD is called only by the new
    // game, seg4:0E67) nor draws a destination (seg5:1E2C only in seg7:372F, 3755 / 3D75),
    // but the start-up game built here for a direct start (--no-title) does; a start through
    // the title takes its generator back to the seed, so the title's first game draws as
    // rally.exe's (and a network game as a hotseat game started the same way).
    void restartSessionRandom() { game_->sessionRandom() = MsRandom(seed_); }
    const Authority& authority() const { return authority_; }
    // The host's clock steps and session rules (stage A3a).
    Authority& host() { return authority_; }
    // The host's clock (stage A3b): the window proposes its clock steps here.
    HostClock& hostClock() { return clock_; }
    // After a load or a status change outside the commands: the slot table from the game.
    void resetControls() { authority_.resetControls(); }
    // A new game with these slots (status 0 / 1 human / 2 computer) and names, handed
    // over into the existing Game object (save codec), so references stay valid.
    // `rounds` > 0 replaces the stage count (window TEMP, DS:A104 / A106).
    // A new game continues the running game's generator (seg1:02A9 seeds only once).
    // `networkGame`: the host starts a network game; rally.exe's name codes of slot 7 do nothing.
    bool newGame(const std::array<uint8_t, kPlayerSlots>& slots, const std::array<std::string, kPlayerSlots>& names,
                 std::string& error, int rounds = 0, bool networkGame = false);
    std::string title() const;
    // Messages of the last command, the town's properties after arriving and the hand.
    void printLog(std::ostream& out) const;
    // Terminal mode (--play) only: returns true when the key belongs to the game (W,
    // Enter, T, I, N, B, PgUp/PgDn, digits, arrows); the commands go through input().
    // The game window has its own keys (GameWindow::mainWindowCommand).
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
    Authority authority_;                     // over *game_, which newGame keeps in place
    HostClock clock_;                         // local policy: every step at once
    LocalInput input_;
    int rounds_ = 0;
    uint16_t seed_ = 1;                       // the session generator's seed (srand)
    int cardTarget_ = -1;                     // T: target player with three or more players
    int pendingNails_ = -1;                   // hand slot waiting for a direction key
    int offerCursor_ = 0;                     // card field: selected offer (PgUp / PgDn)
    RisikoTicker ticker_;                     // Risiko: time of the next light change
    Uint32 risikoHold_ = 0;                   // Risiko: lights wait for the blink
};

} // namespace dtvr
