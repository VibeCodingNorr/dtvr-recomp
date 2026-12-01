// SPDX-License-Identifier: GPL-3.0-only
// What one viewer may know of a game (no SDL; docs/architecture.md "Stand A5").
//
// Built by the host from its Game for a viewer slot (-1: a spectator without a slot).
// Left out: the random generator, the deck order (only the card shop's offer by type,
// TableState::shopOffers), other players' investments (rally.exe does not show them),
// the event countdown, Dr. Drago's countdown, the computers' plans and every hand but the
// viewer's own (other players' hands as their counts; user decision 2026-12-01: hands
// hidden, played cards and card films public as in hotseat). The obstacle question
// (seg2:24A6, text 600 with the card picture) is the acting player's alone. The views read
// a PublicState through TableState exactly as they read the host's Game.
#pragma once

#include "game.hpp"
#include "table_state.hpp"

#include <vector>

namespace dtvr {

class PublicState : public TableState {
    friend class ProtocolCodec; // src/protocol_state.cpp encodes it for the wire
public:
    PublicState(const Game& game, int viewer);
    // An empty state on the installation's towns, filled by the protocol decoder.
    explicit PublicState(const std::vector<Town>& towns);

    int viewer() const { return viewer_; }

    GamePhase phase() const override { return phase_; }
    int currentPlayer() const override { return current_; }
    const Calendar& calendar() const override { return calendar_; }
    double cash(int player) const override { return economy_.money(player).cash; }
    int playerField(int player) const override { return players_[size_t(player)].field; }
    std::string playerName(int player) const override;
    const std::array<std::string, kPlayerSlots>& playerNames() const override { return names_; }
    const std::vector<PlayerSlot>& players() const override { return players_; }
    int origin() const override { return origin_; }
    int destination() const override { return destination_; }
    int allowance() const override { return allowance_; }
    int stepsTaken() const override { return stepsTaken_; }
    bool moveComplete() const override { return moveComplete_; }
    std::vector<uint16_t> distanceTable() const override { return distances_; }
    uint16_t routeMaskForDisplay() const override { return routeMask_; }
    const DragoState& drago() const override { return drago_; }
    const Economy& economy() const override { return economy_; }
    std::vector<int> ranking() const override { return ranking_; }
    const std::vector<Town>& towns() const override { return *towns_; }
    int propertyMode() const override { return propertyMode_; }
    bool yellowCardPending() const override { return yellowPending_; }
    bool nailsInWater() const override { return nailsInWater_; }
    int handCount(int player) const override { return handCounts_[size_t(player & 7)]; }
    const Hand& hand(int player) const override;
    int cardTypeOfSlot(int deckSlot) const override;
    std::vector<CardOffer> shopOffers() const override { return shopOffers_; }

    // The obstacle question for the viewer: none unless the viewer is the acting player.
    const Game::ObstacleQuestion& obstacleQuestion() const { return question_; }
    EventKind investmentOffer() const { return offer_; }
    const ObstacleTable& obstacles() const { return obstacles_; }
    int remainingStages() const { return remaining_; }
    bool eastOpen() const { return eastOpen_; }

private:
    int viewer_ = -1;
    GamePhase phase_ = GamePhase::Roll;
    int current_ = 0;
    Calendar calendar_;
    std::vector<PlayerSlot> players_;
    std::array<std::string, kPlayerSlots> names_;
    int origin_ = -1, destination_ = -1, remaining_ = 0;
    int allowance_ = 0, stepsTaken_ = 0;
    bool moveComplete_ = false;
    std::vector<uint16_t> distances_;
    uint16_t routeMask_ = 0;
    DragoState drago_;
    Economy economy_;
    std::vector<int> ranking_;
    const std::vector<Town>* towns_;
    int propertyMode_ = 0xFF;
    bool yellowPending_ = false, nailsInWater_ = false, eastOpen_ = false;
    std::array<int, kPlayerSlots> handCounts_{};
    Hand ownHand_{};
    Hand hidden_{};
    std::array<int, 8> ownTypes_{};
    std::vector<CardOffer> shopOffers_;
    Game::ObstacleQuestion question_;
    EventKind offer_ = EventKind::None;
    ObstacleTable obstacles_;
};

// The notices a viewer gets (the event filter): the obstacle question (buttons Yes / No,
// seg6:51EA mode 4) only for the acting player, every other message for all, but a card
// picture (a card of the acting player's hand) only for him. The viewer log
// Game::messages (with card names) never leaves the host: no message carries it.
// The owner is the message's Notice::actor (the acting player when it was made), `actingSlot`
// only for a message without one.
std::vector<Notice> noticesFor(const std::vector<Notice>& notices, int viewer, int actingSlot);

} // namespace dtvr
