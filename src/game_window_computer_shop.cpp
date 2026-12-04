// SPDX-License-Identifier: GPL-3.0-only
// A computer's card shop plan played in the card shop (game_window.hpp; seg3:4266,
// shop_replay.hpp; round computer-card-shop).
#include "game_window.hpp"

namespace dtvr {

// seg3:4437 opens the shop for the computer as for a human (the frame's shop block opens
// it once the stop's plan is pending); for a computer it sets state 12 and pumps until the
// window is gone (seg3:45E2-4602), and seg3:4266 sends the shop its keys. They go to the
// view directly, behind computerTurnFilter. seg3:4266 has no seg2:5C02 test: a takeover
// meanwhile does not stop it.
void GameWindow::updateComputerShop() {
    Game& g = play_.game();
    CardShopView& shop = screen_.cardShop();
    if (!g.computerShop().pending || screen_.title()) {
        shopReplay_.clear();
        return;
    }
    if (!shopReplay_.active()) {
        if (!shop.isOpen()) return; // not shown yet
        std::vector<CardShopReplay::Entry> entries;
        for (const AiAction& a : g.computerShop().actions) entries.push_back({a.kind, a.value});
        shopReplayTurn_ = g.turnSerial();
        shopReplay_.start(std::move(entries), replayTiming(), replayNow());
        return;
    }
    if (shopReplayTurn_ != g.turnSerial() || !shop.isOpen()) {
        // A human who took over closed the shop: seg3:4266's keys find no window (DS:94D6 = 0).
        shopReplay_.clear();
        play_.hostClock().propose(ClockKind::CloseComputerShop).event.result;
        return;
    }
    if (recompMenu_.isOpen() || screen_.messages().open()) return; // recomp: the step waits
    CardShopState d;
    d.modeOpen = shop.modeOpen();
    d.activeChoice = shop.activeChoice();
    d.entryIndex = g.computerShopIndex();
    const CardShopOp op = shopReplay_.poll(replayNow(), d);
    if (op.kind == CardShopOp::None) return;
    computerOpDone();
    const uint8_t flags = performShopOp(op);
    // A network game's clients make the same step (protocol 14), with the cards after it.
    shareComputerStep(ComputerWindow::Shop, uint8_t(op.kind), op.value,
                      op.kind == CardShopOp::CardReturn ? screen_.cardShop().itemCount(g) : -1, flags);
}

uint8_t GameWindow::performShopOp(const CardShopOp& op) {
    Game& g = play_.game();
    CardShopView& shop = screen_.cardShop();
    using Op = CardShopOp;
    uint8_t flags = 0;
    switch (op.kind) {
    case Op::None: break;
    case Op::Back: handleCardShop(keyDownEvent(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE)); break; // seg3:46D6, silent
    case Op::Header: // DS:9C9A, seg3:5231, then VK_RETURN: the mode opens with Plopp02 (seg3:4724 / 477C)
        shop.chooseHeader(op.value);
        handleCardShop(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN));
        break;
    case Op::Card: shop.chooseCard(op.value); break; // DS:A0EA, no sound
    case Op::CardReturn: { // seg3:47E8 / 4909: the purchase or sale of the chosen card
        const auto action = shop.handle(keyDownEvent(SDLK_RETURN, SDL_SCANCODE_RETURN), g);
        using Kind = CardShopView::Action::Kind;
        if (action.sound >= 0) sound_.play(2, action.sound);
        if (action.kind != Kind::Buy && action.kind != Kind::Sell) {
            play_.hostClock().propose(ClockKind::SkipComputerShop).event.result;
            break;
        }
        const Game::ComputerShop& plan = g.computerShop();
        const bool sale = action.kind == Kind::Sell;
        const int type = sale ? g.deck().typeOfSlot(g.hand(g.currentPlayer())[size_t(action.value)]) : action.value;
        const bool planned = plan.next < plan.actions.size() && plan.actions[plan.next].value == type
                             && (plan.actions[plan.next].kind == 1) == sale;
        bool done = false;
        if (planned) {
            done = play_.hostClock().propose(ClockKind::PressComputerShop).event.result;
        } else { // the card reached is not the planned one (a human who took over chose another)
            play_.hostClock().propose(ClockKind::SkipComputerShop).event.result;
            done = play_.input().act(sale ? CommandKind::SellCard : CommandKind::BuyCard, action.value);
        }
        cardShopDone(sale, done);
        const bool handEmpty = g.currentPlayer() >= 0 && g.handCount(g.currentPlayer()) == 0; // seg3:4A1B
        flags = uint8_t(kStepActed | (done ? kStepResult : 0) | (handEmpty ? kStepExtra : 0));
        break;
    }
    case Op::Close: // seg3:4423: DestroyWindow, no sound
        shop.close();
        play_.hostClock().propose(ClockKind::CloseComputerShop).event.result;
        break;
    }
    return flags;
}

} // namespace dtvr
