// SPDX-License-Identifier: GPL-3.0-only
// A computer's forced sale played in the statistics (game_window.hpp; seg1:50D1,
// sale_replay.hpp; round computer-forced-sale).
#include "game_window.hpp"

namespace dtvr {

// seg1:4EA8(0) opens the forced sale for the computer as for a human (the frame opens it
// once the list is pending); for a computer it sets state 14 and pumps until the window is
// gone (seg1:5089-50A9), and seg1:50D1 sends the window its keys. They go to the view
// directly, behind computerTurnFilter. seg1:50D1 has no seg2:5C02 test: a takeover
// meanwhile does not stop it.
void GameWindow::updateComputerSale() {
    Game& g = play_.game();
    EstatesView& estates = screen_.estates();
    if (!g.computerSale().pending || screen_.title()) {
        saleReplay_.clear();
        return;
    }
    if (!saleReplay_.active()) {
        if (!estates.isOpen() || !estates.forced()) return; // not shown yet
        saleReplayTurn_ = g.turnSerial();
        saleReplay_.start(g.computerSale().list.size(), replayTiming(), replayNow());
        return;
    }
    if (saleReplayTurn_ != g.turnSerial() || !estates.isOpen() || !estates.forced()) {
        // Closed meanwhile (a human who took over): seg1:50D1's keys find no window (DS:44 = 0).
        saleReplay_.clear();
        play_.hostClock().propose(ClockKind::CloseComputerSale).event.result;
        return;
    }
    if (recompMenu_.isOpen() || screen_.messages().open()) return; // recomp: the step waits
    const std::vector<EstateRow> rows = screen_.estateRows();
    ForcedSaleState d;
    d.row = estates.selected() < 0 ? 0xFF : estates.selected();
    d.count = int(rows.size());
    const Game::ComputerSale& sale = g.computerSale();
    if (sale.next < sale.list.size()) // seg1:520F-525B: the row of {town, entry} in DS:3FC8
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].town == sale.list[sale.next].first && rows[i].entry == sale.list[sale.next].second) {
                d.target = int(i);
                break;
            }
    const ForcedSaleOp op = saleReplay_.poll(replayNow(), d);
    if (op.kind == ForcedSaleOp::None) return;
    computerOpDone();
    const uint8_t flags = performSaleOp(op);
    // A network game's clients make the same step (protocol 14), with the rows after it.
    shareComputerStep(ComputerWindow::Sale, uint8_t(op.kind), -1,
                      op.kind == ForcedSaleOp::RowReturn ? int(screen_.estateRows().size()) : -1, flags);
}

uint8_t GameWindow::performSaleOp(const ForcedSaleOp& op) {
    Game& g = play_.game();
    EstatesView& estates = screen_.estates();
    using Op = ForcedSaleOp;
    uint8_t flags = 0;
    switch (op.kind) {
    case Op::None: break;
    case Op::Right: handleEstates(keyDownEvent(SDLK_RIGHT, SDL_SCANCODE_RIGHT)); break;
    case Op::Left: handleEstates(keyDownEvent(SDLK_LEFT, SDL_SCANCODE_LEFT)); break;
    case Op::Return: handleEstates(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN)); break; // Plopp02
    case Op::Down: handleEstates(keyDownEvent(SDLK_DOWN, SDL_SCANCODE_DOWN)); break;
    case Op::Up: handleEstates(keyDownEvent(SDLK_UP, SDL_SCANCODE_UP)); break;
    case Op::RowReturn: { // seg1:57A4: the sale of the selected row, as a human's Enter
        const auto action = estates.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), screen_.estateRows());
        if (action.kind != EstatesView::Action::Kind::ForcedSell) {
            play_.hostClock().propose(ClockKind::SkipComputerSale).event.result;
            break;
        }
        const Game::ComputerSale& sale = g.computerSale();
        const bool planned = sale.next < sale.list.size() && sale.list[sale.next].first == action.town
                             && sale.list[sale.next].second == action.entry;
        bool sold = false;
        if (planned) {
            sold = play_.hostClock().propose(ClockKind::PressComputerSale).event.result;
        } else { // the row reached is not the planned one (a human who took over moved it)
            play_.hostClock().propose(ClockKind::SkipComputerSale).event.result;
            sold = play_.input().act(CommandKind::ForcedSell, action.town, action.entry);
        }
        const bool unlocked = forcedSellDone(sold);
        flags = uint8_t(kStepActed | (sold ? kStepResult : 0) | (unlocked ? kStepExtra : 0));
        if (unlocked) saleReplay_.addWait(passWait(0x2EE)); // seg1:5896 inside the SendMessage
        break;
    }
    case Op::Close: // seg1:5320: DestroyWindow, no sound
        estates.close();
        play_.hostClock().propose(ClockKind::CloseComputerSale).event.result;
        break;
    }
    return flags;
}

} // namespace dtvr
