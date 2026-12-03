// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (protocol 14, round mp-net-computer-catchup): a computer's window steps in a network
// game (game_window.hpp). The host's window makes them on its clock (game_window_computer*.cpp)
// and sends each as it makes it; a client's window opens the same windows and makes each step
// when it comes, with the host's result, so it shows what the host's (and the hotseat) screen
// shows. The computers' plans never reach a client (src/snapshot_mirror.cpp).
#include "game_window.hpp"

#include <iostream>

namespace dtvr {

static_assert(uint8_t(TownReplayOp::Close) == kComputerStepMaxOp[size_t(ComputerWindow::Town)]);
static_assert(uint8_t(CardShopOp::Close) == kComputerStepMaxOp[size_t(ComputerWindow::Shop)]);
static_assert(uint8_t(ForcedSaleOp::Close) == kComputerStepMaxOp[size_t(ComputerWindow::Sale)]);
static_assert(kCardPressFocus + 1 == 1 && kCardPressSpace + 1 == 2 && kTargetChoiceClose + 1 == 1);

void GameWindow::shareComputerStep(ComputerWindow window, uint8_t op, int value, int aux, uint8_t flags) {
    if (!netHost_) return;
    ComputerStepMessage m;
    m.window = window;
    m.op = op;
    m.value = value < -1 || value > 65535 ? -1 : value;
    m.aux = aux < -1 || aux > 65535 ? -1 : aux;
    m.flags = flags;
    netHost_->shareComputerStep(m);
}

// A window opens once this window's presentation is where the host's was when it opened it:
// its vehicle has arrived (the drive runs on this window's clock), the balloon has landed and
// the finish has played (seg1:4BDD, seg3:4437, seg1:4EA8 and seg3:0887 open after the stop's
// drive; the host's opening conditions, without the computer's plan). The steps after it come
// in order behind it.
bool GameWindow::computerStepReady(const ComputerStepMessage& s) {
    if (s.op != kComputerStepOpen || s.window == ComputerWindow::Menu || s.window == ComputerWindow::Target) return true;
    return !moving_ && !screen_.carrying() && !screen_.finish().active();
}

bool GameWindow::takeComputerStep(const ComputerStepMessage& s) {
    if (!computerStepReady(s)) {
        heldComputerStep_ = s; // the host's later messages wait behind it (NetClientSession::release)
        return false;
    }
    applyComputerStep(s);
    return true;
}

void GameWindow::updateHeldComputerStep() {
    if (!heldComputerStep_ || !netClient_ || !computerStepReady(*heldComputerStep_)) return;
    const ComputerStepMessage s = *heldComputerStep_;
    heldComputerStep_.reset();
    applyComputerStep(s);
    netClient_->release();
}

void GameWindow::applyComputerStep(const ComputerStepMessage& s) {
    if (screen_.title()) return; // the game it belongs to has gone
    Game& g = play_.game();
    EstatesView& estates = screen_.estates();
    CardShopView& shop = screen_.cardShop();
    const bool acted = s.flags & kStepActed, result = s.flags & kStepResult, extra = s.flags & kStepExtra;
    if (options_.netTrace)
        std::cerr << "TRACE t=" << SDL_GetTicks() << " CLIENT computer step " << int(s.window) << ":" << int(s.op)
                  << " v=" << s.value << " a=" << s.aux << " f=" << int(s.flags) << "\n";
    if (s.op == kComputerStepOpen) { // not counted: the host counts the steps in the windows
        switch (s.window) {
        case ComputerWindow::Card:
            if (!cards_.isOpen() && cards_.open(g, s.value == 0 ? -1 : s.value)) cardWindowState_ = turnState();
            break;
        case ComputerWindow::Town:
            estates.open(s.value, extra);
            estatesStopSerial_ = g.turnSerial();
            estatesStopTown_ = s.value;
            break;
        case ComputerWindow::Shop:
            shopSerial_ = g.turnSerial();
            shop.open(g);
            break;
        case ComputerWindow::Sale: estates.openForcedSale(s.value); break;
        default: break;
        }
        return;
    }
    computerOpDone();
    switch (s.window) {
    case ComputerWindow::Menu: // seg4:0B76: the computer's first command closes ONFIELD
        if (menu_.isOpen() && menu_.name() == "ONFIELD") menu_.close();
        computerMenuTurn_ = g.turnSerial(); // not opened afterwards in this turn
        break;
    case ComputerWindow::Card:
        if (s.op == 1) { // seg3:41DA: the red frame, no sound
            if (cards_.isOpen()) cards_.focusSlot(s.value);
            break;
        }
        if (!cards_.isOpen()) break; // seg3:41F0: Space finds no card
        {
            const CardView::Input input = cards_.key(SDLK_SPACE, 0);
            if (input.sound >= 0) sound_.play(2, input.sound); // Plopp02 (seg1:0FAB)
        }
        if (extra) { // the discard's drop ends the window (seg3:1057)
            cards_.close();
        } else if (s.value > 0) { // SELPLAYER for the computer (seg2:5546): the target focused
            std::vector<int> candidates;
            for (int p = 0; p < kPlayerSlots; ++p)
                if (s.value & (1 << p)) candidates.push_back(p);
            std::array<uint8_t, kPlayerSlots> status{};
            for (int p = 0; p < kPlayerSlots; ++p) status[size_t(p)] = g.players()[size_t(p)].status;
            screen_.selectPlayer().open(candidates, status);
            screen_.selectPlayer().focusPlayer(s.aux); // seg2:5555-5564
        }
        break; // a played card closes the window with the host's state (turnState)
    case ComputerWindow::Target: screen_.selectPlayer().close(); break; // seg2:5580
    case ComputerWindow::Town: {
        const TownReplayOp op{TownReplayOp::Kind(s.op), s.value};
        if (op.kind == TownReplayOp::RowReturn) { // seg1:5583 with the host's result
            estates.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), screen_.estateRows());
            if (acted) estatesRowDone(result, s.aux);
        } else if (op.kind == TownReplayOp::CardSpace) { // seg3:41F0
            const CardView::Input input = cards_.isOpen() ? cards_.key(SDLK_SPACE, 0) : CardView::Input{};
            if (input.sound >= 0) sound_.play(2, input.sound);
            if (result) report();
            else if (cards_.isOpen()) cards_.close();
        } else if (op.kind == TownReplayOp::Close) { // seg1:4BC9
            estates.close();
        } else if (op.kind != TownReplayOp::CardMissing) {
            performTownOp(op); // keys and the focus only: no command
        }
        break;
    }
    case ComputerWindow::Shop: {
        const CardShopOp op{CardShopOp::Kind(s.op), s.value};
        if (op.kind == CardShopOp::CardReturn) { // seg3:47E8 / 4909 with the host's result
            const bool sale = shop.activeChoice() == 1;
            const auto action = shop.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), g);
            if (action.sound >= 0) sound_.play(2, action.sound);
            if (acted) cardShopDone(sale, result, s.aux, extra);
        } else if (op.kind == CardShopOp::Close) { // seg3:4423
            shop.close();
        } else {
            performShopOp(op);
        }
        break;
    }
    case ComputerWindow::Sale: {
        const ForcedSaleOp op{ForcedSaleOp::Kind(s.op)};
        if (op.kind == ForcedSaleOp::RowReturn) { // seg1:57A4 with the host's result
            estates.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), screen_.estateRows());
            if (acted) forcedSellDone(result, s.aux, extra ? 1 : 0);
        } else if (op.kind == ForcedSaleOp::Close) { // seg1:5320
            estates.close();
        } else {
            performSaleOp(op);
        }
        break;
    }
    }
}

} // namespace dtvr
