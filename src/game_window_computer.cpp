// SPDX-License-Identifier: GPL-3.0-only
// The computer drives the original windows (game_window.hpp; plan in docs/formats.md
// "Computers in the windows"): its card press in the card window, seg3:4161.
#include "game_window.hpp"

#include "computer_replay.hpp"

namespace dtvr {

// State 3 (seg5:6F4F) posts 0x407 after ONFIELD's hold: the card window opens as for a
// human's "Karte einsetzen" (seg4:0930 -> seg3:0887(2)); the discard of a full hand opens
// it after text 403 (seg3:1057 -> 0887(0)). One pass later seg3:4161 focuses the card
// (seg3:41DA), waits seg6:0F60(1500) and posts 0x7EF / Space to the focused button
// (seg3:41F0), which plays Plopp02 and sends the card's WM_COMMAND (seg1:0F9C) as a
// human's Space. The keys go to the view directly, behind computerTurnFilter (seg1:00D2
// lets the posted 0x7EF pass). seg3:4161 has no seg2:5C02 test: a takeover meanwhile does
// not stop it, and its Space then reaches whatever has the focus.
void GameWindow::updateComputerCard() {
    Game& g = play_.game();
    const Game::ComputerCard& card = g.computerCard();
    if (!cardPress_.active()) {
        if (card.slot < 0 || cards_.isOpen() || moving_ || screen_.carrying() || screen_.messages().open() || screen_.title())
            return; // also not while the balloon flies (seg3:28ED runs its loops first)
        if (!cards_.open(g, card.discard ? -1 : 2)) { // nothing to show: play it as before
            if (g.pressComputerCard()) report();
            return;
        }
        cardWindowState_ = turnState();
        cardPressTurn_ = g.turnSerial();
        cardPress_.start(cardPressSteps(), replayTiming(), SDL_GetTicks());
        return;
    }
    // A new game, a load or the title replaced the game the press belongs to.
    if (card.slot < 0 || cardPressTurn_ != g.turnSerial() || screen_.title()) {
        cardPress_.clear();
        return;
    }
    if (recompMenu_.isOpen()) return; // recomp: the step waits behind the Escape menu
    switch (cardPress_.take(SDL_GetTicks())) {
    case kCardPressFocus:
        if (cards_.isOpen()) cards_.focusSlot(card.slot); // SetFocus: the red frame, no sound
        break;
    case kCardPressSpace: {
        if (!cards_.isOpen()) { // a human who took over closed the window: Space finds no card
            g.dropComputerCard();
            break;
        }
        if (!g.isComputer(g.currentPlayer())) { // taken over: the focused card plays as his
            g.dropComputerCard();
            SDL_Event space{};
            space.type = SDL_KEYDOWN;
            space.key.keysym.sym = SDLK_SPACE;
            space.key.keysym.scancode = SDL_SCANCODE_SPACE;
            handleCardWindow(space);
            break;
        }
        const CardView::Input input = cards_.key(SDLK_SPACE, 0);
        if (input.sound >= 0) sound_.play(2, input.sound); // Plopp02 (seg1:0FAB)
        if (card.discard) { // seg3:1057's drop ends the discard window; the stop reports it
            g.pressComputerCard();
            cards_.close();
        } else if (g.pressComputerCard()) {
            report();
        }
        break;
    }
    default: break;
    }
}

} // namespace dtvr
