// SPDX-License-Identifier: GPL-3.0-only
// What the views read of a game (no SDL; docs/architecture.md "Stand A5"): the host's Game
// and a client's redacted PublicState (src/public_state.hpp) both provide it. The panel,
// the card window and its play path, the card shop, the town dialog's rows, the
// statistics, STAT, the year balance's board, the overview map and the message window's
// texts read only this. Hidden information goes through hand(), cardTypeOfSlot() and
// shopOffers(), which a PublicState answers for its viewer alone.
#pragma once

#include "board.hpp"
#include "cards.hpp"
#include "drago.hpp"
#include "economy.hpp"
#include "rules.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dtvr {

// Game::Phase (see there).
enum class GamePhase { Roll, Move, Arrived, GameOver, Risiko, Balance, Statement };

class TableState {
public:
    virtual ~TableState() = default;
    virtual GamePhase phase() const = 0;
    virtual int currentPlayer() const = 0;
    virtual const Calendar& calendar() const = 0;
    virtual double cash(int player) const = 0;
    virtual int playerField(int player) const = 0;
    virtual std::string playerName(int player) const = 0;
    virtual const std::array<std::string, kPlayerSlots>& playerNames() const = 0;
    virtual const std::vector<PlayerSlot>& players() const = 0;
    virtual int origin() const = 0;
    virtual int destination() const = 0;
    virtual int allowance() const = 0;
    virtual int stepsTaken() const = 0;
    virtual bool moveComplete() const = 0;
    virtual std::vector<uint16_t> distanceTable() const = 0;
    virtual uint16_t routeMaskForDisplay() const = 0;
    virtual const DragoState& drago() const = 0;
    virtual const Economy& economy() const = 0;
    virtual std::vector<int> ranking() const = 0;
    virtual const std::vector<Town>& towns() const = 0;
    virtual int propertyMode() const = 0;
    virtual bool yellowCardPending() const = 0;
    virtual bool nailsInWater() const = 0;
    virtual int handCount(int player) const = 0;
    // A player's hand slots (deck slots, Deck::kTaken where empty). A PublicState gives
    // its viewer's own hand; another player's slots all read Deck::kTaken.
    virtual const Hand& hand(int player) const = 0;
    // The card type of a deck slot (-1 unknown); a PublicState knows its viewer's cards.
    virtual int cardTypeOfSlot(int deckSlot) const = 0;
    // The card shop's offer (seg3:4437 ff.): the first card of each type left in the deck,
    // by type. CardOffer::position is the offer's index in this list, not its deck position,
    // which would tell the next card drawn (the deck order is never shown).
    virtual std::vector<CardOffer> shopOffers() const = 0;
};

} // namespace dtvr
