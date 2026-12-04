// SPDX-License-Identifier: GPL-3.0-only
// The client's mirror of the host's game (stage B4b, docs/architecture.md "Stand B4b"): a
// snapshot with everything the viewer may not know replaced, which the client's game window
// shows as it shows a local game, and the host's messages and cues put into its queues.
#include "snapshot.hpp"

#include <algorithm>
#include <random>

namespace dtvr {

std::string SnapshotCodec::encodeFor(const Game& game, int viewer, uint32_t shuffleSeed) {
    Game c(game); // the presentation taps are not copied
    const int acting = game.escapePlayer();
    // The generator: not the host's (it would tell every coming draw).
    c.rng_ = MsRandom(1);
    // The deck: only the shop's offer is shown (one card of each type left, seg3:5813(0)),
    // at positions that tell nothing; the other cards are left out, so neither the next
    // card nor the deck's content can be read.
    std::vector<uint8_t> order(c.deck_.order().size(), Deck::kTaken);
    std::vector<size_t> free(order.size());
    for (size_t i = 0; i < free.size(); ++i) free[i] = i;
    std::mt19937 shuffle(shuffleSeed);
    std::shuffle(free.begin(), free.end(), shuffle);
    size_t used = 0;
    for (const CardOffer& o : cardShopOffers(game.deck_)) order[free[used++]] = uint8_t(game.deck_.slotAt(o.position));
    c.deck_.restore(order, game.deck_.pointer(), game.deck_.returnPointer());
    // Every hand as the host has it (user decision 2026-12-02: a network game shows what the
    // hotseat screen shows; the panel shows the hand of the player on turn).
    // The state before a human's roll is a whole save, generator included: the mirror gets
    // only whether the roll can be taken back (seg2:69AD asks DS:9AD8 on the owner's screen).
    if (!c.rollUndo_.empty()) c.rollUndo_ = Game::kMirroredRollUndo;
    c.aiCarry_.clear();
    c.messages_.clear();  // the viewer log names drawn cards
    c.drago_.countdown = 0;     // DS:3DB4, not shown
    c.events_.countdown = 0;    // DS:A108, not shown
    c.events_.hold = 0;         // DS:A111: when events may come again, not shown
    // The event places (DS:680C / 6AC4 / 69F0 / 7170) index the place tables cyclically
    // (events.cpp nextNessiePlace ...): they would tell the next place. The window does not
    // read them (an event's place comes with its message, Notice::focusX / variant).
    c.places_ = EventPlaces{};
    // The computers' plans (route, card, town, shop and sale plans) tell what they will do
    // next; the client's window shows their results and replays none of them.
    c.aiRoute_.clear();
    c.aiRoutePlanned_ = false;
    c.aiCard_ = Game::ComputerCard{};
    c.aiTown_ = Game::ComputerTown{};
    c.aiShop_ = Game::ComputerShop{};
    c.aiSale_ = Game::ComputerSale{};
    // events_.turns stays: the number of player changes is seen by all (the music follows it).
    if (viewer < 0 || viewer != acting) c.question_ = Game::ObstacleQuestion{};
    std::array<Obstacle, ObstacleTable::kSlots> slots = c.obstacles_.slots();
    for (Obstacle& o : slots) // investments are not shown (only the investor's own)
        if ((o.type == kProfessorInvestment || o.type == kFootballInvestment) && o.player != viewer) o = Obstacle{};
    c.obstacles_.restore(slots);
    return encode(c);
}

bool SnapshotCodec::applyMirror(Game& mirror, const std::string& text, std::string& error) {
    // The window has not taken everything yet: the queues stay (decode clears them).
    std::vector<Notice> notices;
    notices.swap(mirror.notices_);
    std::vector<SoundCue> sounds;
    sounds.swap(mirror.sounds_);
    std::vector<FilmCue> films;
    films.swap(mirror.films_);
    std::vector<std::string> music;
    music.swap(mirror.music_);
    const bool ok = decode(mirror, text, error);
    mirror.notices_ = std::move(notices);
    mirror.sounds_ = std::move(sounds);
    mirror.films_ = std::move(films);
    mirror.music_ = std::move(music);
    return ok;
}

void SnapshotCodec::injectNotice(Game& mirror, Notice n) { mirror.notices_.push_back(std::move(n)); }
void SnapshotCodec::injectSound(Game& mirror, const SoundCue& s) { mirror.sounds_.push_back(s); }
void SnapshotCodec::injectFilm(Game& mirror, const FilmCue& f) { mirror.films_.push_back(f); }
void SnapshotCodec::injectMusic(Game& mirror, const std::string& m) { mirror.music_.push_back(m); }

const char* filmSound(int film) {
    switch (film) { // the card films' sounds (game_cards.cpp)
    case 1: return "Naegel.wav";
    case 2: return "Sab.wav";
    case 3: return "Zucker.wav";
    case 4: return "Punch.wav";
    default: return "";
    }
}

} // namespace dtvr
