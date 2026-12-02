// SPDX-License-Identifier: GPL-3.0-only
#include "public_state.hpp"

#include "authority.hpp"

namespace dtvr {

PublicState::PublicState(const Game& g, int viewer)
    : viewer_(viewer >= 0 && viewer < kPlayerSlots ? viewer : -1), phase_(g.phase()), current_(g.currentPlayer()),
      calendar_(g.calendar()), players_(g.players()), names_(g.playerNames()), origin_(g.origin()),
      destination_(g.destination()), remaining_(g.remainingStages()), allowance_(g.allowance()),
      stepsTaken_(g.stepsTaken()), moveComplete_(g.moveComplete()), distances_(g.distanceTable()),
      routeMask_(g.routeMaskForDisplay()), drago_(g.drago()), economy_(g.economy()), ranking_(g.ranking()),
      towns_(&g.towns()), propertyMode_(g.propertyMode()), yellowPending_(g.yellowCardPending()),
      nailsInWater_(g.nailsInWater()), eastOpen_(g.eastOpen()), shopOffers_(g.shopOffers()),
      offer_(g.investmentOffer()), obstacles_(g.obstacles()) {
    drago_.countdown = 0; // DS:3DB4: when his form changes next is not shown
    for (int p = 0; p < kPlayerSlots; ++p) {
        handCounts_[size_t(p)] = g.players()[size_t(p)].status ? g.handCount(p) : 0;
        hands_[size_t(p)] = g.hand(p); // every hand (user decision 2026-12-02)
        for (size_t s = 0; s < hands_[size_t(p)].size(); ++s) types_[size_t(p)][s] = g.cardTypeOfSlot(hands_[size_t(p)][s]);
    }
    if (viewer_ >= 0 && viewer_ == Authority::actingSlot(g)) question_ = g.obstacleQuestion();
    // Investments (Professor / football club, seg8:6FBF) are not shown in rally.exe: only
    // the investor's own stay in his state.
    std::array<Obstacle, ObstacleTable::kSlots> slots = obstacles_.slots();
    for (Obstacle& o : slots)
        if ((o.type == kProfessorInvestment || o.type == kFootballInvestment) && o.player != viewer_) o = Obstacle{};
    obstacles_.restore(slots);
}

PublicState::PublicState(const std::vector<Town>& towns)
    : players_(size_t(kPlayerSlots)), economy_(towns, kPlayerSlots), towns_(&towns) {
    for (Hand& h : hands_) h.fill(Deck::kTaken);
    for (auto& t : types_) t.fill(-1);
}

std::string PublicState::playerName(int player) const {
    if (player >= 0 && player < kPlayerSlots && !names_[size_t(player)].empty()) return names_[size_t(player)];
    return "Spieler " + std::to_string(player + 1); // as Game::playerName
}

const Hand& PublicState::hand(int player) const { return hands_[size_t(player & 7)]; }

int PublicState::cardTypeOfSlot(int deckSlot) const {
    if (deckSlot == Deck::kTaken) return -1;
    for (int p = 0; p < kPlayerSlots; ++p)
        for (size_t s = 0; s < hands_[size_t(p)].size(); ++s)
            if (hands_[size_t(p)][s] == deckSlot) return types_[size_t(p)][s];
    return -1;
}

std::vector<Notice> noticesFor(const std::vector<Notice>& notices, int viewer, int actingSlot) {
    std::vector<Notice> out;
    for (const Notice& n : notices) {
        const int owner = n.actor >= 0 ? n.actor : actingSlot; // the actor when it was made
        if (viewer == owner) out.push_back(n);
        else if (n.buttons != 4) // the question stays the acting player's (his answer)
            out.push_back(n);        // card pictures too: the hands are public (2026-12-02)
    }
    return out;
}

} // namespace dtvr
