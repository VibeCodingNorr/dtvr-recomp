// SPDX-License-Identifier: GPL-3.0-only
// A computer's town plan played in the town dialog ESTATES (game_window.hpp; seg1:49D4,
// town_replay.hpp; round computer-town-dialog).
#include "game_window.hpp"

namespace dtvr {

// seg1:4BDD opens ESTATES for the computer as for a human (the frame's town block opens
// it once the stop's plan is pending); for a computer it sets state 13 and pumps until
// the window is gone (seg1:4D93-4DB5), and seg1:49D4 sends the dialog its keys. They go
// to the view directly, behind computerTurnFilter (SendMessage never passes seg1:00D2).
// seg1:49D4 has no seg2:5C02 test: a takeover meanwhile does not stop it.
void GameWindow::updateComputerTown() {
    Game& g = play_.game();
    EstatesView& estates = screen_.estates();
    const Game::ComputerTown& plan = g.computerTown();
    if (!plan.pending || screen_.title()) {
        townReplay_.clear();
        return;
    }
    if (!townReplay_.active()) {
        if (!estates.isOpen() || estates.statistics() || estates.town() != plan.town) return; // not shown yet
        std::vector<TownDialogReplay::Entry> entries;
        for (const AiAction& a : plan.actions) entries.push_back({a.kind, a.value});
        townReplayTurn_ = g.turnSerial();
        townReplay_.start(std::move(entries), replayTiming(), replayNow());
        return;
    }
    if (townReplayTurn_ != g.turnSerial() || !estates.isOpen() || estates.statistics()) {
        // A human who took over closed the dialog: seg1:49D4's keys find no window (DS:44 = 0).
        townReplay_.clear();
        play_.hostClock().propose(ClockKind::CloseComputerTown).event.result;
        return;
    }
    // recomp: the step waits behind the Escape menu; a message (the blocked cards' text
    // 1020 of the card window) runs modally inside the executor's SendMessage.
    if (recompMenu_.isOpen() || screen_.messages().open()) return;
    TownDialogState d;
    d.tabOpen = estates.tab() != EstatesTab::None;
    d.activeItem = estates.tab() == EstatesTab::Buy ? 0 : estates.tab() == EstatesTab::Sell ? 1 : 0xFF;
    d.row = estates.selected() < 0 ? 0xFF : estates.selected();
    d.cardModeSet = g.propertyMode() != 0xFF;
    d.cardWindowOpen = cards_.isOpen();
    const TownReplayOp op = townReplay_.poll(replayNow(), d);
    if (op.kind == TownReplayOp::None) return;
    computerOpDone();
    const uint8_t flags = performTownOp(op);
    // A network game's clients make the same step (protocol 14), with the rows after it.
    shareComputerStep(ComputerWindow::Town, uint8_t(op.kind), op.value,
                      op.kind == TownReplayOp::RowReturn ? int(screen_.estateRows().size()) : -1, flags);
}

uint8_t GameWindow::performTownOp(const TownReplayOp& op) {
    Game& g = play_.game();
    EstatesView& estates = screen_.estates();
    using Op = TownReplayOp;
    uint8_t flags = 0;
    switch (op.kind) {
    case Op::None: break;
    case Op::Back: handleEstates(keyDownEvent(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE)); break; // Plopp02
    case Op::Header: // DS:3FB6, seg1:7272, then VK_RETURN: a tab (Plopp02) or Karte's card window
        estates.focusHeader(op.value);
        handleEstates(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN));
        break;
    case Op::Down: handleEstates(keyDownEvent(SDLK_DOWN, SDL_SCANCODE_DOWN)); break;
    case Op::Up: handleEstates(keyDownEvent(SDLK_UP, SDL_SCANCODE_UP)); break;
    case Op::RowReturn: { // seg1:5583: the purchase of the selected row, as a human's Enter
        const auto action = estates.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), screen_.estateRows());
        if (action.kind != EstatesView::Action::Kind::Row) {
            play_.hostClock().propose(ClockKind::SkipComputerTown).event.result;
            break;
        }
        const Game::ComputerTown& plan = g.computerTown();
        const bool planned = plan.next < plan.actions.size() && plan.actions[plan.next].value == action.entry;
        bool done = false;
        if (planned) {
            done = play_.hostClock().propose(ClockKind::PressComputerTown).event.result;
        } else { // the row reached is not the planned one (a human who took over moved it)
            play_.hostClock().propose(ClockKind::SkipComputerTown).event.result;
            done = play_.input().act(estates.tab() == EstatesTab::Sell ? CommandKind::SellProperty
                                                                        : CommandKind::BuyProperty,
                                     action.entry);
        }
        estatesRowDone(done);
        flags = uint8_t(kStepActed | (done ? kStepResult : 0));
        break;
    }
    case Op::CardFocus: // seg3:41DA: the red frame, no sound
        if (cards_.isOpen()) cards_.focusSlot(op.value);
        break;
    case Op::CardSpace: { // seg3:41F0: Space on the focused card: Plopp02, the card's handler
        const CardView::Input input = cards_.isOpen() ? cards_.key(SDLK_SPACE, 0) : CardView::Input{};
        if (input.sound >= 0) sound_.play(2, input.sound);
        bool played = false;
        if (input.id >= 0 && input.id == op.value) played = play_.hostClock().propose(ClockKind::PressComputerTown).event.result;
        else play_.hostClock().propose(ClockKind::SkipComputerTown).event.result;
        flags = uint8_t(kStepActed | (played ? kStepResult : 0));
        if (played) report();
        // recomp: a card that did not play leaves DS:3FC6 at 0xFF, where seg1:4ADC would
        // wait for good; the window closes instead and the plan goes on (not traced further).
        else if (cards_.isOpen()) cards_.close();
        break;
    }
    case Op::CardMissing: play_.hostClock().propose(ClockKind::SkipComputerTown).event.result; break; // recomp: see TownReplayOp
    case Op::Close: // seg1:4BC9: DestroyWindow, no sound
        estates.close();
        play_.hostClock().propose(ClockKind::CloseComputerTown).event.result;
        break;
    }
    return flags;
}

} // namespace dtvr
