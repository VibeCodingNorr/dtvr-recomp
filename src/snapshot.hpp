// SPDX-License-Identifier: GPL-3.0-only
// The host's complete snapshot of a game (no SDL; docs/architecture.md "Stand A4").
//
// A save (src/save.cpp, docs/save-format.md) is what rally.exe writes at a turn start and
// loads like rally.exe (game_load.cpp draws again); it leaves out the state inside a turn.
// A snapshot is an exact copy for the host: the save's records with the generator restored
// plus every field a save leaves out — the phases Balance and Statement with the
// suspended player change, a pending spin and its undo, the obstacle question, a stop at a
// barrier, the last field's decision, a computer's turn between stages and its window
// plans, the TimeOut timer, the Risiko window's flags, the stop's follow-ups, the flow
// switches, the session rules, the driver names and the presentation counters. Restoring
// it and going on equals going on from the original (tests/snapshot_test.cpp). Left out:
// the presentation queues (notices, sounds, films, music, the viewer log), which the host
// hands out as they are produced, and the map-derived barrier links (built from the
// installation). Saves are unchanged (no new kSaveFormat).
#pragma once

#include "game.hpp"

#include <cstdint>
#include <string>

namespace dtvr {

// The sound of card film `film` (1 Nägel, 2 Schlafen, 3 Zucker, 4 Punch), "" otherwise.
const char* filmSound(int film);

class SnapshotCodec {
public:
    static constexpr int kVersion = 1;
    static std::string encode(const Game& game);
    // On failure `game` is unchanged and `error` says why. The game must be built on the
    // same board and towns (the save's data fingerprint is checked).
    static bool decode(Game& game, const std::string& text, std::string& error);
    // FNV-1a 64 of encode(game): the state hash of the replay tests and logs.
    static uint64_t hash(const Game& game);

    // The client's mirror (snapshot_mirror.cpp, stage B4b). encodeFor: the host's game as
    // `viewer` may see it — no generator, the deck reduced to the shop's offer at shuffled
    // positions, other hands as placeholders of their size, no countdowns, no undo text, no
    // viewer log, the obstacle question only for the acting player, only the viewer's
    // investments; PublicState(mirror, viewer) equals PublicState(host, viewer).
    static std::string encodeFor(const Game& game, int viewer, uint32_t shuffleSeed);
    // The mirror takes such a snapshot; the messages and cues not yet taken stay queued.
    static bool applyMirror(Game& mirror, const std::string& text, std::string& error);
    // The host's messages and cues into the mirror's queues as made (sequence numbers kept).
    static void injectNotice(Game& mirror, Notice n);
    static void injectSound(Game& mirror, const SoundCue& s);
    static void injectFilm(Game& mirror, const FilmCue& f);
    static void injectMusic(Game& mirror, const std::string& m);

private:
    static bool fill(Game& game, const std::string& text, std::string& error);
};

} // namespace dtvr
