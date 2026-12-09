// SPDX-License-Identifier: GPL-3.0-only
// Input of the game's dialogs (game_window.hpp): Risiko, the investment offer, Nägel,
// the Flugzeug booking, the target choice, the card window, the card shop and the
// town dialog ESTATES. Each returns true when it took the event.
#include "game_window.hpp"

#include "board.hpp"
#include "card_window_choice.hpp"
#include "panel.hpp"

#include <iostream>

namespace dtvr {

void GameWindow::finishInvest(const InvestView::Result& r) {
    if (r.sound >= 0) sound_.play(2, r.sound); // seg8:7152 / 7285 / 72A9: seg1:2C9B(2, n, 0)
    if (!r.done) return;
    screen_.invest().close();
    const Game& g = play_.game();
    const int turn = g.turnSerial(); // a network game's state may follow later
    const bool own = netClient_ && !replaying_ && g.currentPlayer() == remoteSlot_;
    if (r.amount > 0 && play_.input().act(CommandKind::Invest, r.amount)) report();
    else { play_.input().act(CommandKind::DeclineInvestment); report(); }
    investClosed_.close(turn, own ? netClient_->lastSent() : 0); // its own last command
}

void GameWindow::updateInvest() {
    InvestView& invest = screen_.invest();
    Game& g = play_.game();
    const int p = g.currentPlayer();
    // RECOMP: a save of the rebuild taken while an offer was open (rally.exe answers it
    // inside nextPlayer before its autosave, seg2:07EF -> 0837) gets its window again;
    // the text's random(2) variant is not saved, so the first text of the pair is shown.
    // Recomp, a network game: the offer this window answered stays in its game until the
    // owner's command has reached the host (and its state this window): no second window
    // then (round mp-net-parity5; rally.exe answers it inside seg8:714C at once), unless the
    // host refused that command (round mp-net-parity8, predicted_close.hpp).
    followPredictedClose(investClosed_, g.investmentOffer() != EventKind::None);
    if (!screen_.title() && !invest.isOpen() && g.investmentOffer() != EventKind::None && !g.hasNotices()
        && !investClosed_.holds(g.turnSerial()) && !moving_ && !screen_.carrying() && !screen_.messages().open()
        && p >= 0) {
        const bool professor = g.investmentOffer() == EventKind::Professor;
        Notice n;
        n.text = professor ? 5321 : 5401;
        NoticeArg who;
        who.kind = NoticeArg::Kind::Player;
        who.player = p;
        n.args.push_back(who);
        const auto t = screen_.texts().find(n.text);
        invest.open(professor, t == screen_.texts().end() ? std::string() : formatNotice(t->second, n, g), g.cash(p),
                    SDL_GetTicks());
    }
    // seg6:0FB4: on a computer's turn the modal loop posts 0x7EF (wParam 8) to the window
    // after 2500 ms (DS:85AE) times the pause factor (seg6:0E3A), 100 ms once a demo ends
    // (DS:16), never while a FLIC runs (DS:A050); seg1:0176 turns it into WM_KEYDOWN
    // VK_BACK and seg8:73B9 -> 714C declines. The wait starts when the window is in front
    // (the rebuild's message window can still show the change's messages); the recomp menu
    // holds it.
    if (!invest.isOpen() || p < 0 || !g.isComputer(p)) return; // a human's: his key (replayed elsewhere)
    if (screen_.messages().open() || screen_.film().active() || recompMenu_.isOpen()) {
        invest.restartWait(SDL_GetTicks());
        return;
    }
    const Uint32 wait = g.demoEnding() ? 100 : Uint32(2500 * screen_.settings().pauseFactor())
                                                 / Uint32(screen_.settings().computerTempo); // recomp: Computerzüge
    if (SDL_GetTicks() - invest.openedAt() > wait) finishInvest(invest.timeout());
}

// seg7:6A76-6ABB: no message pump during the CHANCE blink (held_input.hpp). The next pump
// dispatches its keys and clicks in order: for a further level to the Risiko window
// (focus seg7:6832), whose seg7:6C0D / 6C71 set a flag noticed after the first wait
// (68C5) with the level's light; after a dark press or the win to the message window with
// 41002 / 41003, which takes the focus (seg6:5362) before its modal loop. Every pump
// filters them first (seg1:00D2). Recomp: display keys and the quit question stay live.
bool GameWindow::queueRisikoInput(const SDL_Event& event) {
    switch (event.type) {
    case SDL_KEYDOWN: case SDL_KEYUP: case SDL_TEXTINPUT: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
        return risikoInput_.offer(event);
    default: return false;
    }
}

void GameWindow::releaseRisikoInput() {
    for (const SDL_Event& event : risikoInput_.release()) dispatchEvent(event); // shared as at that pump
}

bool GameWindow::handleGameDialog(const SDL_Event& event) {
    const bool click = event.type == SDL_MOUSEBUTTONDOWN;
    SaveView& saveDialog = screen_.saveDialog();
    // Risiko (seg7:6BF0): WM_KEYDOWN (seg7:6C0D) presses CHANCE with Return, Space or C
    // and STOP with Escape, Backspace or S; other keys do nothing. WM_LBUTTONDOWN
    // (seg7:6C71) uses the two button areas. Computers press inside the tick. 6C0D reads
    // only wParam, so auto-repeated keys press too (and are ignored while a flag is set).
    if (play_.game().phase() == Game::Phase::Risiko && !elsewhere(play_.game().currentPlayer())
        && !screen_.messages().open() && !menu_.isOpen() && !saveDialog.isOpen()) {
        int button = 0;
        if (click && event.button.button == SDL_BUTTON_LEFT)
            button = screen_.risiko().buttonAt(event.button.x, event.button.y);
        else if (event.type == SDL_KEYDOWN)
            button = RisikoView::keyButton(event.key.keysym.sym);
        // The key only sets the flag (no repaint); the loop notices it when its running
        // wait ends (seg7:68C5) and draws the pressed button then (Game::RisikoState
        // shownButton). Input of the blink arrives here only after it (queueRisikoInput).
        if (button && play_.input().act(button == 1 ? CommandKind::RisikoPress : CommandKind::RisikoStop)) report();
        if (button || event.type == SDL_KEYDOWN || click) return true;
    }
    if (screen_.invest().isOpen() && !screen_.messages().open()) { // seg8:7098
        const Game& g = play_.game();
        if (g.currentPlayer() >= 0 && elsewhere(g.currentPlayer())) {
            // seg1:00D2 drops keys and buttons while a computer is the current player
            // (GameWindow::computerTurnFilter took them already); kept as a guard.
            return true;
        }
        finishInvest(screen_.invest().handle(event));
        return true;
    }
    if (screen_.nails().isOpen()) { // seg3:1E5E
        const int d = screen_.nails().handle(event);
        if (d != 0) screen_.nails().close();
        if (d > 0 && play_.input().act(CommandKind::PlayCard, nailsCardSlot_, d)) report();
        return true;
    }
    if (screen_.flight().isOpen()) { // seg3:3384
        const FlightView::Result r = screen_.flight().handle(event);
        if (const int fx = screen_.flight().takeSound(); fx >= 0) sound_.play(2, fx);
        if (r.closed) screen_.messages().push(Notice{8300, {}}); // Bodennebel over Brussels
        if (r.cancel) screen_.flight().close();
        if (!r.town.empty()) {
            screen_.flight().close();
            // seg3:32CE: the town whose name equals the booked one (_fstricmp).
            const int town = townByName(towns_, r.town);
            if (town >= 0 && play_.input().act(CommandKind::PlayCard, flightCardSlot_, town)) report();
        }
        return true;
    }
    if (screen_.selectPlayer().isOpen() && targetChoice_.active()) {
        // The computer's SELPLAYER after a takeover (seg1:00D2 no longer filters): a chosen
        // button destroys the window (seg2:56B9), but seg2:556C's wait goes on and then sets
        // DS:94BC to the computer's target (seg2:5574), so the card keeps that target.
        const SbButtonGroup::Input input = screen_.selectPlayer().handle(event);
        if (input.sound >= 0) sound_.play(2, input.sound);
        if (input.id >= 0) screen_.selectPlayer().close();
        return true;
    }
    if (screen_.selectPlayer().isOpen()) { // SELPLAYER (seg2:5386)
        const SbButtonGroup::Input input = screen_.selectPlayer().handle(event);
        if (input.sound >= 0) sound_.play(2, input.sound);
        if (input.id >= 0 && targetCardSlot_ == -2) {
            // seg2:5E93: the chosen driver changes between human and computer; for
            // the current one the computer turn starts or ends (seg5:6CE8 / 6BF2).
            screen_.selectPlayer().close();
            if (play_.input().act(CommandKind::SwitchDriver, input.id)) report();
        } else if (input.id >= 0) {
            screen_.selectPlayer().close();
            if (play_.input().act(CommandKind::PlayCard, targetCardSlot_, input.id)) report();
        } // no cancel: only a chosen player closes the window (seg2:56B9, F5)
        return true;
    }
    if (handleCardWindow(event)) return true;
    if (screen_.cardShop().isOpen()) return handleCardShop(event);
    return handleEstates(event);
}

bool GameWindow::handleCardShop(const SDL_Event& event) { // seg3:4640
    const auto action = screen_.cardShop().handle(event, play_.game());
    using Kind = CardShopView::Action::Kind;
    if (action.sound >= 0) sound_.play(2, action.sound);
    if (action.kind == Kind::Buy || action.kind == Kind::Sell) {
        const bool sale = action.kind == Kind::Sell;
        const bool done = play_.input().act(sale ? CommandKind::SellCard : CommandKind::BuyCard, action.value);
        // Recomp, a network game: decided elsewhere, the predicted outcome answers at once
        // (LocalInput::predicted, round mp-net-parity6) and the list after the sale is its.
        const Game* after = play_.input().predicted();
        if (done && after)
            cardShopDone(sale, done, screen_.cardShop().itemCount(*after), after->handCount(after->currentPlayer()) == 0,
                         false);
        else
            cardShopDone(sale, done);
    } else if (action.kind == Kind::Close) { // Beenden: the stop ends the turn
        screen_.cardShop().close();
        play_.input().act(CommandKind::EndTurn);
        report();
    }
    return true;
}

void GameWindow::cardShopDone(bool sale, bool done, int count, bool handEmpty, bool decidedHere) {
    sound_.play(2, done ? 2 : 7); // seg3:4861 / 4850 (sale seg3:4943): Plopp02 or Zaehler2
    CardShopView& shop = screen_.cardShop();
    const bool back = done && sale && (count >= 0 ? shop.afterSale(count, handEmpty) : shop.afterSale(play_.game()));
    if (options_.netTrace) std::cerr << "TRACE shop sale=" << sale << " done=" << done << " back=" << back << "\n";
    if (back) { // the posted VK_BACK
        SDL_Event key = keyDownEvent(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE);
        SDL_PushEvent(&key);
    }
    if (done && decidedHere) report();
}

bool GameWindow::handleCardWindow(const SDL_Event& event) {
    if (!cards_.isOpen()) return false; // the card buttons; Escape / Backspace cancel (WM_COMMAND 0xFFFF)
    const bool click = event.type == SDL_MOUSEBUTTONDOWN;
    // SBBUTTON (seg1:0E78): a card plays when the button is released over it,
    // or by space / Return on the focused card; arrows move the focus.
    CardView::Input input;
    if (click && event.button.button == SDL_BUTTON_LEFT)
        input = cards_.mouseDown(event.button.x, event.button.y);
    else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT)
        input = cards_.mouseUp(event.button.x, event.button.y);
    else if (event.type == SDL_KEYDOWN)
        input = cards_.key(event.key.keysym.sym, event.key.keysym.mod);
    if (input.sound >= 0) sound_.play(2, input.sound);
    if (input.cancel) { // seg4:0B0A: mask 1 back to the town dialog, 2 back to the turn menu
        if (play_.game().yellowCardPending()) sound_.play(2, 7); // mask 0: refused with sound 7
        else cards_.close();
        return true;
    }
    if (input.id >= 0) {
        const int slot = input.id;
        // seg4:0A8D: an enabled card goes to the dispatcher seg3:0E11(slot + 0x78, 1)
        // in either mask (town dialog seg4:0AA8, before spinning seg4:0AE6).
        Game& g = play_.game();
        const CardWindowChoice choice = cardWindowChoice(g, slot);
        using Step = CardWindowChoice::Step;
        switch (choice.step) {
        case Step::Discard: // seg3:1057: discard mode, the clicked card is dropped
            if (play_.input().act(CommandKind::DiscardForCard, slot)) report();
            cards_.close();
            break;
        case Step::ChooseTarget: { // seg2:51EA: SELPLAYER
            std::array<uint8_t, kPlayerSlots> status{};
            for (int p = 0; p < kPlayerSlots; ++p) status[size_t(p)] = g.players()[size_t(p)].status;
            targetCardSlot_ = slot;
            screen_.selectPlayer().open(choice.candidates, status);
            break;
        }
        case Step::Nails: // seg3:1C96: the direction window
            nailsCardSlot_ = slot;
            screen_.nails().open(g.nailsDirections());
            break;
        case Step::Flight: // seg3:31D5: the booking window
            flightCardSlot_ = slot;
            screen_.flight().open(g.eastOpen(), g.remainingStages() == 0);
            break;
        case Step::Play: // the card's handler (seg3:0EDB), never the town purchase
            if (play_.input().act(CommandKind::PlayCard, slot, choice.target)) report();
            break;
        case Step::None: break;
        }
        return true;
    }
    // A right click does nothing: the canvas passes it to RALLY (seg8:018C), which
    // opens RIGHTBTN only with DS:96A0, cleared while the card window is up (seg3:092D).
    if (event.type == SDL_KEYDOWN || click) return true; // the window keeps the keyboard
    return false;
}

// The town dialog's Karte: the card window for property cards (mask 1).
void GameWindow::openEstateCards() {
    Game& g = play_.game();
    sound_.play(2, 2); // seg1:54B2
    if (cards_.open(g, 1)) { // seg1:54C1 -> seg3:0887(1): no seg2:0B08 (blocked cards) here
        cardWindowState_ = turnState();
        cardsFromEstates_ = true;
    }
}

void GameWindow::estatesRowDone(bool done, int count, bool decidedHere) {
    sound_.play(2, done ? 2 : 7); // seg1:5598 / 55D0 (5633 / 566B): Plopp02 or Zaehler2
    if (!done) return;
    screen_.estates().afterAction(count >= 0 ? count : int(screen_.estateRows().size())); // seg1:55A5 / 5646: VK_DOWN
    if (decidedHere) report();
}

bool GameWindow::forcedSellDone(bool sold, int count, int unlocked) {
    EstatesView& estates = screen_.estates();
    Game& g = play_.game();
    sound_.play(2, sold ? 2 : 7); // seg1:57F7 / 58DE
    if (!sold) return false;
    estates.afterForcedSale(count >= 0 ? count : int(screen_.estateRows().size()));
    report();
    // seg1:5857: no sellable value left or cash >= 0 in the forced variant: unlock, wait
    // seg6:0F60(0x2EE) (23 passes of 20 ms) and post VK_BACK twice (seg1:58A7 / 58BB): the
    // first leaves the sale mode, the second closes the dialog (round 147). On a computer's
    // turn seg1:00D2 drops both posted keys (WM_KEYDOWN), as computerTurnFilter does here.
    if (unlocked >= 0 ? !unlocked : !estates.forced() || g.forcedSaleLocked()) return false;
    estates.unlock();
    forcedCloseAt_ = SDL_GetTicks() + Uint32(passWaitPasses(0x2EE) * 20);
    return true;
}

bool GameWindow::handleEstates(const SDL_Event& event) {
    EstatesView& estates = screen_.estates();
    if (!estates.isOpen() || cards_.isOpen()) return false;
    const auto action = estates.handle(event, screen_.estateRows());
    using Kind = EstatesView::Action::Kind;
    // Recomp, a network game: where the command is decided elsewhere its predicted outcome
    // (LocalInput::predicted) answers at once, as rally.exe's window does with the result.
    const auto rowsAfter = [&](bool done) {
        const Game* after = play_.input().predicted();
        return done && after ? int(screen_.estateRows(*after).size()) : -1;
    };
    if (action.kind == Kind::Row) {
        const bool done = play_.input().act(estates.tab() == EstatesTab::Sell ? CommandKind::SellProperty
                                                                       : CommandKind::BuyProperty, action.entry);
        estatesRowDone(done, rowsAfter(done), play_.input().predicted() == nullptr);
    } else if (action.kind == Kind::Tab) {
        sound_.play(2, 2); // seg1:5436 / 546D: Plopp02
    } else if (action.kind == Kind::Cards) {
        openEstateCards();
    } else if (action.kind == Kind::ForcedSell) { // seg1:57A4 -> seg1:8327
        const bool sold = play_.input().act(CommandKind::ForcedSell, action.town, action.entry);
        const Game* after = play_.input().predicted();
        forcedSellDone(sold, rowsAfter(sold), sold && after ? int(estates.forced() && !after->forcedSaleLocked()) : -1);
    } else if (action.kind == Kind::Close && estates.forced()) { // seg1:5748: locked: Zaehler2
        const int turn = play_.game().turnSerial(); // before the EndTurn's player change
        if (play_.input().act(CommandKind::EndTurn)) {
            forcedClosed_.close(turn, netClient_ && !replaying_ ? netClient_->lastSent() : 0); // its own EndTurn
            estates.close();
            report();
        } else {
            sound_.play(2, 7);
        }
    } else if (action.kind == Kind::Close && estates.statistics()) {
        estates.close();
    } else if (action.kind == Kind::Close) { // leaving the town ends the turn (seg1:4DBC, seg2:161D)
        if (action.sound) sound_.play(2, 2); // seg1:54F8
        estates.close();
        play_.input().act(CommandKind::EndTurn);
        report();
    }
    return true; // ESTATES has the focus (seg1:4D79): keys and clicks stay with it
}

} // namespace dtvr
