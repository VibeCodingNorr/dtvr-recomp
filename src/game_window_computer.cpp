// SPDX-License-Identifier: GPL-3.0-only
// The computer drives the original windows (game_window.hpp; plan in docs/formats.md
// "Computers in the windows"): its card press in the card window, seg3:4161.
#include "game_window.hpp"

#include "card_window_choice.hpp"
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
    if (targetChoice_.active() || cardPress_.active()) {
        // A new game, a load or the title replaced the game the press belongs to.
        if (card.slot < 0 || cardPressTurn_ != g.turnSerial() || screen_.title()) {
            cardPress_.clear();
            targetChoice_.clear();
            screen_.selectPlayer().close();
            return;
        }
    }
    if (targetChoice_.active()) {
        if (recompMenu_.isOpen()) return; // recomp: behind the Escape menu
        if (targetChoice_.take(replayNow()) == kTargetChoiceClose) {
            computerOpDone();
            shareComputerStep(ComputerWindow::Target, 1); // protocol 14: the clients' window too
            screen_.selectPlayer().close(); // seg2:5580 (a human's click may have closed it)
            if (play_.hostClock().propose(ClockKind::PressComputerCard).event.result) report(); // the handler goes on with DS:94BC
        }
        return;
    }
    if (!cardPress_.active()) {
        if (card.slot < 0 || cards_.isOpen() || moving_ || screen_.carrying() || screen_.messages().open() || screen_.title())
            return; // also not while the balloon flies (seg3:28ED runs its loops first)
        if (!cards_.open(g, card.discard ? -1 : 2)) { // nothing to show: play it as before
            if (play_.hostClock().propose(ClockKind::PressComputerCard).event.result) report();
            return;
        }
        cardWindowState_ = turnState();
        cardPressTurn_ = g.turnSerial();
        cardPress_.start(cardPressSteps(), replayTiming(), replayNow());
        shareComputerStep(ComputerWindow::Card, kComputerStepOpen, card.discard ? 0 : 2); // protocol 14
        return;
    }
    if (recompMenu_.isOpen()) return; // recomp: behind the Escape menu
    const int pressStep = cardPress_.take(replayNow());
    if (pressStep >= 0) computerOpDone();
    switch (pressStep) {
    case kCardPressFocus:
        if (cards_.isOpen()) cards_.focusSlot(card.slot); // SetFocus: the red frame, no sound
        shareComputerStep(ComputerWindow::Card, 1, card.slot);
        break;
    case kCardPressSpace: {
        // Protocol 14: the clients press Space too; the discard's drop closes their window, a
        // target choice opens SELPLAYER there with the candidates and the target.
        const CardWindowChoice spaceChoice = cardWindowChoice(g, card.slot);
        uint32_t candidates = 0;
        if (!card.discard && spaceChoice.step == CardWindowChoice::Step::ChooseTarget)
            for (int p : spaceChoice.candidates)
                if (p >= 0 && p < kPlayerSlots) candidates |= 1u << p;
        shareComputerStep(ComputerWindow::Card, 2, int(candidates), candidates ? card.target : -1,
                          card.discard ? kStepExtra : 0);
        if (!cards_.isOpen()) { // a human who took over closed the window: Space finds no card
            play_.hostClock().propose(ClockKind::DropComputerCard).event.result;
            break;
        }
        if (!g.isComputer(g.currentPlayer())) { // taken over: the focused card plays as his
            play_.hostClock().propose(ClockKind::DropComputerCard).event.result;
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
            play_.hostClock().propose(ClockKind::PressComputerCard).event.result;
            cards_.close();
            break;
        }
        // A card with a target asks seg2:51EA inside its handler; with more than one
        // eligible player (others, or all for Tschüss's 0xFF) SELPLAYER opens, and for a
        // computer (seg2:5546) it shows the target of the card choice (DS:8D22).
        const CardWindowChoice choice = cardWindowChoice(g, card.slot);
        if (choice.step == CardWindowChoice::Step::ChooseTarget) {
            std::array<uint8_t, kPlayerSlots> status{};
            for (int p = 0; p < kPlayerSlots; ++p) status[size_t(p)] = g.players()[size_t(p)].status;
            screen_.selectPlayer().open(choice.candidates, status);
            screen_.selectPlayer().focusPlayer(card.target); // seg2:5555-5564
            targetChoice_.start(targetChoiceSteps(), replayTiming(), replayNow());
            break;
        }
        if (play_.hostClock().propose(ClockKind::PressComputerCard).event.result) report();
        break;
    }
    default: break;
    }
}

} // namespace dtvr
