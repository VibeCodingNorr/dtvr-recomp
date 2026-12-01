// SPDX-License-Identifier: GPL-3.0-only
// Computer turns (round 16): the seg5 state machine at seg5:6D20 reduced to its
// decisions; see docs/formats.md, "Computer players".
#include "game.hpp"

#include <algorithm>

#include "ai.hpp"

namespace dtvr {

bool Game::setComputer(int player, bool computer) {
    // seg2:5E93 switches a slot between status 1 (human) and 2 (computer).
    if (player < 0 || player >= kPlayerSlots || !players_[size_t(player)].status) return false;
    players_[size_t(player)].status = computer ? 2 : 1;
    return true;
}

bool Game::switchDriver(int player) {
    // seg4:0804: SELPLAYER (seg2:51EA(0xFF)) -> seg2:5E93. MAIN1 is reachable only through
    // ONFIELD's Hauptmenü (seg4:09DE), and ONFIELD opens at the turn start (seg2:0864 ->
    // 068F) and again after its own entries, never after the spin (seg4:0B76 closes it).
    if (phase_ != Phase::Roll || spinPending() || aiTurn_) return false;
    if (player < 0 || player >= kPlayerSlots || !players_[size_t(player)].status) return false;
    players_[size_t(player)].status = players_[size_t(player)].status == 2 ? 1 : 2; // seg2:5EB4-5EDD
    if (player == current_) {
        // seg2:5EEB-5EF5: seg5:6CE8 clears the state machine (DS:8CDC / 8CDE / 4E5C /
        // 4E5E / 8D2A = 0); seg5:6BF2 sets state 1 (card choice) when the player is now a
        // computer. computerAdvance starts there; a human simply goes on with ONFIELD.
        aiTurn_ = false;
        aiSteerless_ = false;
        aiRoute_.clear();
        aiRoutePlanned_ = false;
    }
    return true;
}

bool Game::isComputer(int player) const {
    return player >= 0 && player < kPlayerSlots && players_[size_t(player)].status == 2;
}

std::string Game::playerName(int player) const {
    if (player >= 0 && player < kPlayerSlots && !names_[size_t(player)].empty()) return names_[size_t(player)];
    return "Spieler " + std::to_string(player + 1);
}

bool Game::humansLeft() const {
    for (const PlayerSlot& p : players_)
        if (p.status == 1) return true;
    return false;
}

bool Game::requestDemoEnd() {
    if (humansLeft() || phase_ == Phase::GameOver) return false;
    demoEnd_ = true;
    messages_.push_back("Das Spiel endet beim naechsten Spielerwechsel");
    return true;
}

int Game::escapePlayer() const {
    // DS:94E2: during STAT the new month's first slot (seg2:074E) or the winner, which the
    // rebuild keeps apart from current_ until the change completes.
    return phase_ == Phase::Statement ? statementPlayer_ : current_;
}

Game::EscapeAction Game::computerEscapeAction() const {
    // seg1:00D2 passes the input to seg1:01D7 only while seg2:5C02(DS:94E2) holds: the
    // status byte is 2 and a game runs (DS:94C4). BILANZ clears DS:94C4 while it exists
    // (WM_CREATE seg8:9A5E, WM_DESTROY 9AA3; its pump seg6:03F7 at seg8:895F / 9247 / 9842
    // filters nothing then) and takes Escape itself (seg8:99AC), so the phase is left out;
    // SIEG clears it the same way (seg7:805C) and seg4:075B at the game's end.
    const int p = escapePlayer();
    if (p < 0 || p >= kPlayerSlots || phase_ == Phase::GameOver || phase_ == Phase::Balance || !isComputer(p))
        return EscapeAction::None;
    if (!humansLeft() && demo_) return EscapeAction::DemoEnd; // seg1:0211-021D -> seg2:5CAD
    if (demo_) return EscapeAction::None;                    // seg1:0241: DS:14
    // seg1:024A: DS:10 holds the saved status of a Steuerlos driver from the start of his
    // move (seg2:0A7F / 0AC8, after the spin or an "n Felder" card) until the Return of
    // the arrival restores it (seg2:0CF9-0D15). Before the spin DS:10 is 0, so a
    // computer under Steuerlos can be taken over then like any other.
    if (steerSaved_) return EscapeAction::None;
    return EscapeAction::TakeOver;
}

bool Game::takeOverComputer() {
    if (computerEscapeAction() != EscapeAction::TakeOver) return false;
    const int p = escapePlayer();
    players_[size_t(p)].status = 1; // seg1:0261-026E
    // seg1:0277 -> seg5:6CE8: DS:8CDC / 8CDE / 4E5C / 4E5E / 8D2A = 0. seg5:6D20 acts no
    // more (seg2:5C02 fails), so the human goes on from the current phase.
    aiTurn_ = false;
    aiSteerless_ = false;
    aiRoute_.clear();
    aiRoutePlanned_ = false;
    messages_.push_back(playerName(p) + " wird von einem Menschen gesteuert");
    return true;
}

bool Game::computerControls() const {
    // seg2:5C02: the status byte. Under Steuerlos it is 2 from seg2:0A2F to the Return.
    return isComputer(current_);
}

int Game::portraitStatus(int player) const {
    // seg2:2F50: the portrait of DS:94E2 is P1 while DS:10 = 1, else P<status byte>.
    if (player < 0 || player >= kPlayerSlots) return 0;
    if (player == current_ && steerSaved_ == 1) return 1;
    return players_[size_t(player)].status;
}

bool Game::steerlessTakesWheel() {
    // seg2:0A2F(DS:94E2), called once the move has started: after a spin (seg2:66D1, not
    // while Risiko runs, seg2:6681 -> seg7:672A, and not when seg2:61B7 ended the turn)
    // and after the "n Felder" cards (seg3:3ABA, 3B8D, 3C60, 3D33, 3E06, 3ED9). The move
    // of Risiko (seg7:6BCE) does not call it: the bit then waits for the next spin.
    if (current_ < 0 || current_ >= kPlayerSlots) return false;
    PlayerSlot& p = players_[size_t(current_)];
    if (!(p.flags & kFlagSteerless)) return false;            // seg2:0A50-0A58
    steerSaved_ = p.status;                                     // seg2:0A7F / 0AC8
    p.status = 2;                                               // seg2:0A8F / 0AD8
    p.flags &= uint16_t(~kFlagSteerless);                       // seg2:0AA0 / 0AE9
    // A human (seg2:0A60, before the status change): seg5:6BF2 restarts the state machine
    // (6CE8, state 1; +0x3C is set while driving, so nothing else). Both: seg5:A1CD sets
    // state 5 and DS:8D2A = 1, the route over the spun fields with random(1000) scores.
    // seg2:0A2F returns 1: no seg5:71B3(5) / seg2:3ABD after a spin (seg2:66DC).
    aiTurn_ = true;
    aiPlayer_ = current_;
    aiSteerless_ = true;
    aiRoute_.clear();
    aiRoutePlanned_ = false;
    messages_.push_back(playerName(current_) + " ist steuerlos: der Computer faehrt");
    return true;
}

AiState Game::aiState(bool steerless) const {
    AiState s;
    s.board = &board_;
    s.towns = &towns_;
    s.economy = &economy_;
    s.players = &players_;
    for (int p = 0; p < kPlayerSlots; ++p)
        for (int k = 0; k < 8; ++k) s.handTypes[size_t(p)][size_t(k)] = deck_.typeOfSlot(hands_[size_t(p)][size_t(k)]);
    s.dragoHolder = drago_.holder;
    s.dragoForm = drago_.form;
    s.month = calendar_.month;
    s.year = calendar_.year;
    s.inflation = calendar_.inflation;
    s.remainingStages = remaining_;
    s.destination = destination_;
    s.routeMask = routeMask();
    s.steerless = steerless;
    s.extraCards = computerExtraCards_;
    s.nailsDirections = nailsDirections();
    s.airports = airports_;
    // DS:22 as the computer's code reads it (seg5:7386 / 7E4F / 9B0B): during a turn
    // it always holds the distances from DS:A10D with the mask DS:A10F (round R3b).
    s.fieldDist = distanceTable();
    return s;
}

bool Game::runComputerTurn() {
    // A computer's turn from its card choice, or a Steuerlos drive already started.
    if (!aiTurn_ && (phase_ != Phase::Roll || !computerControls())) return false;
    std::vector<std::string> log;
    bool changed = false;
    for (int guard = 0; guard < 10000; ++guard) {
        const bool done = computerAdvance();
        log.insert(log.end(), messages_.begin(), messages_.end());
        changed |= done;
        if (!done || !aiTurn_) break;
    }
    messages_ = log;
    return changed;
}

void Game::planComputerRoute() {
    // State 5 (seg5:72C2): the route over exactly the spun number of fields (DS:A778);
    // state 6 drives it.
    // seg5:7328 builds the graph with flag 0: only rockfall removes a link, snow / rain /
    // nails are counted and the route crosses them with the player's clearing cards.
    const AiGraph graph = buildAiGraph(board_, routeMask(), obstacles_, true);
    const AiLinkCounts counts = aiLinkCounts(board_, obstacles_);
    const auto dist = aiDistances(graph, destination_);
    aiRoute_ = aiChooseRoute(aiState(aiSteerless_), aiPlayer_, counter_.allowance(), graph, dist, rng_, &counts);
    std::reverse(aiRoute_.begin(), aiRoute_.end()); // taken from the back
    aiRoutePlanned_ = true;
}

namespace {
// aiActing_ while the computer's own calls run (roll / playCard refuse others' on its turn).
struct ActingScope {
    bool& flag;
    explicit ActingScope(bool& f) : flag(f) { flag = true; }
    ~ActingScope() { flag = false; }
};
// The recomp extension cards a computer plays only with ComputerExtraCards: rally.exe's
// computers never play them (docs/formats.md "Computer players"), so there is no
// original card-window press to show; they stay immediate (user decision 2026-12-01).
bool computerExtensionCard(int type) {
    const CardKind kind = cardKind(type);
    return kind == CardKind::Naegel || kind == CardKind::Flugzeug || kind == CardKind::Risiko
           || kind == CardKind::Steuerlos;
}
} // namespace

void Game::computerPlayChoice(int slot, int target, std::vector<std::string>& log) {
    if (slot < 0 || !playCard(slot, target)) roll();
    for (int guard = 0; phase_ == Phase::Risiko && guard < 1000; ++guard) risikoTick(); // presses inside
    log.insert(log.end(), messages_.begin(), messages_.end());
    if (phase_ == Phase::Roll && current_ != aiPlayer_) return; // the card ended the turn
    // Taken over while the press ran (seg2:556C has no seg2:5C02 test after its wait): the
    // card plays, but seg5:6D20 acts no more for a human (seg2:5C02 fails).
    if (!isComputer(aiPlayer_)) return;
    aiTurn_ = true;
    aiRoute_.clear();
    aiRoutePlanned_ = false;
    if (flightReturn_) return; // the arrival follows the posted Return (seg3:3361)
    if (phase_ == Phase::Move) planComputerRoute(); // the move started at once (no slot window)
}

bool Game::pressComputerCard() {
    // The Space of seg3:4161 (seg3:41F0) reaches the card: state 9's card goes to its
    // handler (seg3:0E11 -> 0EDB), the discard window's to seg3:1057's drop.
    const ComputerCard card = aiCard_;
    aiCard_ = ComputerCard{};
    if (card.slot < 0) return false;
    const ActingScope acting(aiActing_);
    if (card.discard) {
        // The stop goes on with the next computerAdvance, which reports the drop with it
        // (one log, as the immediate path's).
        const bool dropped = discardForCard(card.slot);
        aiCarry_ = messages_;
        messages_.clear();
        return dropped;
    }
    std::vector<std::string> log;
    computerPlayChoice(card.slot, card.target, log);
    messages_ = log;
    return true;
}

bool Game::applyTownAction(const AiAction& a) {
    if (a.kind == 2) return playCard(a.value);                    // Karte: the card's handler
    if (a.kind == 1 || a.kind == 3) return sellProperty(a.value); // Verkaufen (3: extension only)
    return buyProperty(a.value);                                  // Kaufen
}

bool Game::pressComputerTownAction() {
    // seg1:4B8E's Return on the row, or seg3:4161's Space on the card: no seg2:5C02 test in
    // seg1:49D4, so after a takeover the key acts for the human the same way.
    if (!aiTown_.pending || aiTown_.next >= aiTown_.actions.size()) return false;
    const AiAction a = aiTown_.actions[aiTown_.next++];
    const ActingScope acting(aiActing_);
    return applyTownAction(a);
}

void Game::skipComputerTownAction() {
    if (aiTown_.pending && aiTown_.next < aiTown_.actions.size()) ++aiTown_.next;
}

void Game::closeComputerTown() {
    if (!aiTown_.pending) return;
    aiTown_ = ComputerTown{};
    aiTownDone_ = aiTurn_; // a computer goes on with its stop; a human who took over with his own
    messages_.clear();     // reported with each key; the rest of the stop starts a new log
}

int Game::shopIndex(const AiAction& a) const {
    // seg3:5813(choice) builds DS:A0F6: Kaufen the first deck position of every card type
    // (seg3:584E-58F4, cardShopOffers), Verkaufen the occupied hand slots (seg3:58FA ff.).
    std::vector<int> list;
    if (a.kind == 0) {
        for (const CardOffer& o : cardShopOffers(deck_)) list.push_back(o.type);
    } else {
        for (uint8_t slot : hands_[size_t(current_)])
            if (deck_.typeOfSlot(slot) >= 0) list.push_back(deck_.typeOfSlot(slot));
    }
    if (list.empty()) return -1; // seg3:42CD: nothing listed, the plan ends
    // seg3:420D: the index of the type in the list, 0 when it is missing; for Kaufen a 0
    // ends the plan (seg3:42FB), so the first offer is never bought this way.
    int index = 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i] == a.value) { index = int(i); break; }
    if (a.kind == 0 && index == 0) return -1;
    return index;
}

bool Game::applyShopAction(const AiAction& a) {
    const int index = shopIndex(a);
    if (index < 0) return false;
    if (a.kind == 0) return buyCard(a.value); // the offer at that index is of this type
    int n = 0;                                // Verkaufen: the hand card at that index
    for (int k = 0; k < 8; ++k)
        if (deck_.typeOfSlot(hands_[size_t(current_)][size_t(k)]) >= 0 && n++ == index) return sellCard(k);
    return false;
}

int Game::computerShopIndex() const {
    if (!aiShop_.pending || aiShop_.next >= aiShop_.actions.size()) return -1;
    return shopIndex(aiShop_.actions[aiShop_.next]);
}

bool Game::pressComputerShopAction() {
    // seg3:43E8's Return on the chosen card; no seg2:5C02 test in seg3:4266.
    if (!aiShop_.pending || aiShop_.next >= aiShop_.actions.size()) return false;
    const AiAction a = aiShop_.actions[aiShop_.next++];
    const ActingScope acting(aiActing_);
    return applyShopAction(a);
}

void Game::skipComputerShopAction() {
    if (aiShop_.pending && aiShop_.next < aiShop_.actions.size()) ++aiShop_.next;
}

void Game::closeComputerShop() {
    if (!aiShop_.pending) return;
    aiShop_ = ComputerShop{};
    aiShopDone_ = aiTurn_;
    messages_.clear();
}

bool Game::pressComputerSaleAction() {
    // seg1:52E5's Return on the row (seg1:57A4 -> 8327); no seg2:5C02 test in seg1:50D1.
    if (!aiSale_.pending || aiSale_.next >= aiSale_.list.size()) return false;
    const auto [town, entry] = aiSale_.list[aiSale_.next++];
    return forcedSell(town, entry);
}

void Game::skipComputerSaleAction() {
    if (aiSale_.pending && aiSale_.next < aiSale_.list.size()) ++aiSale_.next;
}

void Game::closeComputerSale() {
    if (!aiSale_.pending) return;
    aiSale_ = ComputerSale{};
    aiSaleDone_ = aiTurn_;
    messages_.clear();
}

bool Game::computerAdvanceIdle() const {
    // The returns of computerAdvance below that come before any write (messages_ aside).
    if (spinPending() || aiCard_.slot >= 0 || aiTown_.pending || aiShop_.pending || aiSale_.pending || flightReturn_)
        return true;
    if (offer_ != EventKind::None && investmentWindow_) return true;
    return !aiTurn_ && (phase_ != Phase::Roll || !computerControls());
}

bool Game::computerAdvance() {
    const ActingScope acting(aiActing_);
    if (spinPending()) return false; // the window finishes the spin (finishSpin)
    if (aiCard_.slot >= 0) return false; // the card window presses the card (pressComputerCard)
    if (aiTown_.pending) return false;   // the town dialog replays the plan (pressComputerTownAction)
    if (aiShop_.pending) return false;   // the card shop replays the plan (pressComputerShopAction)
    if (aiSale_.pending) return false;   // the statistics replay the forced sale (pressComputerSaleAction)
    if (flightReturn_) return false; // Flugzeug (recomp extension for computers): the window's Return
    if (offer_ != EventKind::None && investmentWindow_) return false; // the window declines (seg6:0FB4)
    std::vector<std::string> log;
    if (aiTurn_) log.swap(aiCarry_); // a pressed discard's messages, reported with the stop
    auto collect = [&] { log.insert(log.end(), messages_.begin(), messages_.end()); };
    auto finish = [&](bool result) { messages_ = log; return result; };
    if (!aiTurn_) {
        if (phase_ != Phase::Roll || !computerControls()) return false;
        // seg5:6BF2 -> 6CE8: DS:8D2A = 0. The card choice reads the Steuerlos bit itself
        // (seg5:7509); seg2:0A2F sets DS:8D2A only once the move has started.
        aiSteerless_ = false;
        aiPlayer_ = current_;
        declineInvestment(); // no window: the decline of its timeout at once (see setInvestmentWindow)
        // State 1: card choice (seg5:7386); without a card the computer spins (state 2).
        const AiCardChoice card = aiChooseCard(aiState(aiSteerless_), aiPlayer_, obstacles_, rng_);
        // State 3 (seg5:6F4F) -> 0x407 opens the card window, state 9 (seg5:6F6A) presses
        // the card (seg3:4161); the draws above are complete, the play's own follow it.
        if (computerCardWindow_ && card.slot >= 0 && !computerExtensionCard(card.type)) {
            aiCard_ = {card.slot, card.target, false};
            return finish(false); // nothing to report yet: the press reports choice and play
        }
        computerPlayChoice(card.slot, card.target, log);
        return finish(true);
    }
    if (phase_ == Phase::Move && !aiRoutePlanned_) {
        // With the slot window the move starts only once that window has closed
        // (finishSpin: seg2:6426 -> seg2:66B9 -> 61B7); seg2:66F9 then sets the
        // computer's state 5 (seg5:71B3(5)), so the route is planned from here.
        planComputerRoute();
        return finish(true);
    }
    if (phase_ == Phase::Move) { // state 6: one field per stage
        bool stepped = false;
        if (!aiRoute_.empty()) {
            const int next = aiRoute_.back();
            aiRoute_.pop_back();
            const int d = aiDirection(board_, players_[size_t(aiPlayer_)].field, next);
            stepped = d <= 3 && step(Direction(d + 1));
            collect();
        }
        if (!stepped) aiRoute_.clear();
        if (phase_ == Phase::Move && aiRoute_.empty()) { // no route: the state machine would wait
            log.push_back("Computer: keine Route gefunden");
            aiTurn_ = false;
            return finish(false);
        }
        return finish(true);
    }
    aiTurn_ = false;
    // seg2:0CF9: the Return gave a Steuerlos human his status back; seg5:6D20 does nothing
    // more for him (seg2:5C02 fails), he handles his field himself.
    if (!isComputer(aiPlayer_)) return finish(true);
    if (phase_ == Phase::Arrived && yellowPending_) { // seg3:1128: seg5:7CD2 picks the card to drop
        const int slot = aiLeastValuableCard(aiState(aiSteerless_), aiPlayer_);
        if (computerCardWindow_ && slot >= 0) { // seg3:4161 presses it in the discard window
            aiTurn_ = true;                     // the stop goes on after the press
            aiCard_ = {slot, -1, true};
            return finish(false);
        }
        if (slot >= 0) discardForCard(slot);
        collect();
    }
    if (phase_ == Phase::Arrived && aiSaleDone_) { // the statistics have replayed the forced sale
        aiSaleDone_ = false;
        endTurn();
        collect();
        return finish(true);
    }
    if (phase_ == Phase::Arrived) {
        // State 13 (seg5:7079): the town plan of seg5:8F01, executed by seg1:49D4.
        const int field = players_[size_t(aiPlayer_)].field;
        if (aiFollowUps_) {
            // the stop's follow-ups are running (below)
        } else if (aiTownDone_ || aiShopDone_) { // the window has replayed the plan: the stop goes on
            aiTownDone_ = aiShopDone_ = false;
        } else if (atCardField()) { // state 12: seg5:7D85 / 7E4F, executed by seg3:4266 (sales first)
            const std::vector<AiAction> plan =
                aiCardShopPlan(aiState(aiSteerless_), aiPlayer_, cardShopOffers(deck_), rng_);
            // seg2:15AE opens the shop at every card field stop (no seg2:5C02 test).
            if (computerShopWindow_) {
                aiShop_ = ComputerShop{true, plan, 0};
                aiTurn_ = true;     // the stop goes on after the shop
                aiCarry_.swap(log); // reported with the rest of the stop
                messages_.clear();
                return false;
            }
            for (const AiAction& a : plan) {
                if (shopIndex(a) < 0) break; // seg3:42CD / 42FD: the plan ends
                applyShopAction(a);
                collect();
            }
        } else if (townAt(field) >= 0) {
            const AiTownPlan plan = aiTownPlan(aiState(aiSteerless_), aiPlayer_, field);
            // seg1:4BDD opens ESTATES at every town stop (seg2:141A / 1588, no seg2:5C02
            // test), an empty plan included; seg1:49D4 then plays the plan in it. The
            // recomp extension's plans have no original sequence: immediate, no dialog.
            if (computerTownWindow_ && !plan.extension) {
                aiTown_ = ComputerTown{true, townAt(field), plan.actions, 0};
                aiTurn_ = true;        // the stop goes on after the dialog
                aiCarry_.swap(log);    // reported with the rest of the stop
                messages_.clear();
                return false;
            }
            for (const AiAction& a : plan.actions) {
                applyTownAction(a);
                collect();
            }
        }
        // seg2:15A6 / 15B8 / 1438 ff.: Dr. Drago's action, or the announcement and his
        // placement at a reached destination, follow the dialog and precede seg2:1618. One
        // step per call when it has something to show (its message, the announcement
        // seg7:372F): the window presents it before nextPlayer, as rally.exe runs it inside
        // the field action (round computer-escape-probe; the same draws in the same order).
        aiFollowUps_ = true;
        while (followUp_ != FollowUp::None)
            if (followUpStep()) {
                aiTurn_ = true;
                collect();
                return finish(true);
            }
        aiFollowUps_ = false;
        collect();
        // seg1:4E39 -> seg1:4EA8: state 14 (seg5:70B5) sells by the plan of seg5:962A,
        // executed through the statistics window (seg1:50D1).
        if (cash(aiPlayer_) < 0 && sellableValue(aiPlayer_) > 0) {
            forcedSale_ = true;
            const auto list = aiForcedSale(aiState(aiSteerless_), aiPlayer_);
            if (computerSaleWindow_) { // seg1:4EA8(0) opens the statistics for computers too
                aiSale_ = ComputerSale{true, list, 0};
                aiTurn_ = true;     // the turn ends after the window
                aiCarry_.swap(log); // reported with the end of the turn
                messages_.clear();
                return false;
            }
            for (const auto& [town, entry] : list) forcedSell(town, entry);
            collect();
        }
        endTurn();
        collect();
    }
    return finish(true);
}

} // namespace dtvr
