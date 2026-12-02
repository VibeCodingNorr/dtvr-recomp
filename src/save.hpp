// SPDX-License-Identifier: GPL-3.0-only
// Native, versioned save format (docs/architecture.md, "Save files"; format in
// docs/save-format.md). Independent of the original game's save files.
#pragma once

#include "game.hpp"

#include <cstdint>
#include <string>

namespace dtvr {

constexpr int kSaveFormat = 10;    // layout (1: no Risiko record, 2: no demo record, 3: no stages record,
                                   // 4: no extensions record, 5: no worth records, 6: no flow records,
                                   // 7: no edition record, i.e. a German save; 8: no colorcycle
                                   // record, i.e. Colorcycle on; 9: no network records, i.e. no
                                   // network players)
constexpr int kRulesRevision = 63; // rule reconstruction round the state belongs to (26: draws of the
                                   // blocked card window and the investment offer; 27: draws at the
                                   // stage end, seg2:12D8 / 136F / 1231 and seg7:3B4E; 28: the
                                   // year balance's draws, seg8:88DF / 8C49 / 8C57; 29: one more
                                   // per player, seg8:8E38; 30: the next destination before the
                                   // announcement's draw and without the old stage start; 31: the
                                   // scene start random(3) of rain, snow and flood, seg8:517B; 32:
                                   // Nägel fall into the water on a seaway, seg3:1CCF; 33: a shut-in
                                   // player's move is shortened or ends, seg2:61B7; 34: Nägel fall
                                   // into the water on sea fields, the plane state +0x2D = 2;
                                   // 35: the closing draw of the year balance, seg8:9605;
                                   // 36: Nägel only towards an available direction, seg3:225A;
                                   // 37: the TimeOut fines after "n Felder" cards, seg2:3B0E;
                                   // 38: the forced sale after an arrival in debt, seg1:4E39;
                                   // 39: Dr. Drago's start side random(3) at a form change,
                                   // seg2:459C; 40: the year balance's announcement and
                                   // closing draws follow the show, seg8:8E38 / 9605;
                                   // 41: Schulden at any balance, seg3:17E0; Abkaufen buys
                                   // free entries, seg1:806C; 42: the settlement only for
                                   // players in play, entries 0..7, values cleared per
                                   // player, the year's rent and worth, seg1:85F9 / 8BC6;
                                   // 43: Konto with one player in play, seg3:15C9; the
                                   // year balance's closing letter per spoken result,
                                   // seg8:913D; 44: the horn draw random(1) on a field
                                   // with another driver, seg2:2676; Konferenz copies
                                   // the facing, seg3:3092; 45: the Master-Rallye start
                                   // cells random(12 - n) and Dr. Drago to the leader,
                                   // seg2:5CDE / 5FCA; Brussels as the last destination,
                                   // seg7:4B89; seg2:04AD re-places Dr. Drago after Punch,
                                   // Flugzeug and Tschüss; start facing seg2:5067;
                                   // 46: the month's cash flow +0x4A and +0x62,
                                   // seg2:59E6 / 5A47 / seg1:8A33; +0x52 / +0x4A cleared
                                   // after every month, seg1:8CBA; STAT, seg1:972F;
                                   // 47: Dr. Drago at a stage change by the distances
                                   // from the destination reached, unsigned, seg2:1495;
                                   // 48: Tschüss / Flugzeug carry the player out of the
                                   // zoomed canvas view, inclusive, then random(3),
                                   // seg3:28ED / seg2:46C8; Flugzeug sets the player down
                                   // there first, seg3:3272; Mitspieler only at the turn
                                   // start, the computer from its card choice, seg5:6BF2;
                                   // 49: loading as rally.exe's loader, seg8:AF67-B06A and
                                   // the turn start seg2:0407 (Game::resumeLoaded); the
                                   // hand order seg2:3CF1 at every turn start and after
                                   // the card shop, seg2:0473 / seg3:48B1 / 49CC;
                                   // 50: Return ends Verdoppeln and the TimeOut timer,
                                   // not the player change, seg2:0CE8 / 0CEE;
                                   // 51: Dr. Drago's laugh random(1) before every
                                   // message of his, seg2:BB48 (BC8B / BD84 / BE78 /
                                   // BF8C / C067); an empty torn slot gives a property,
                                   // seg2:BE96; 52: [Setup] Colorcycle as a rule input:
                                   // off, the event trigger never skips for a season,
                                   // seg5:1929; 53: Nägel spins one reel after the
                                   // nails, WM_COMMAND 0x2710, seg3:1E42-1E50; 54: Dr.
                                   // Drago acts after the town dialog and the card shop,
                                   // seg2:15A6 / 15B8; the next stage (A104 - 1, its
                                   // draws, Dr. Drago) after the town dialog of the
                                   // destination, seg2:141A / 1438 ff.; 55: the turn
                                   // start seg2:0407 for every candidate, sleepers too,
                                   // seg2:07F4 / 0801 before 0806; bit 3 cleared once,
                                   // seg2:072D); 56: Dr. Drago changes hands at
                                   // every field reached forward and when a step back
                                   // leaves a field, seg2:1F5E / 1F92 / 1FA0 / 2057;
                                   // 57: the stop in front of a barrier or obstacle,
                                   // seg2:1EA3 / 2246-2257, only the reversing key
                                   // returns, seg2:2180-219A / 22E1, the horn check
                                   // on the field after the return; 58: the computer's
                                   // route over the flag-0 graph, crossing snow / rain /
                                   // nails with its clearing cards, seg5:7328 / 8453; the
                                   // card choice's distances over flag 1, seg5:73F0;
                                   // 59: Steuerlos takes the wheel only once the move
                                   // has started, the victim plays and spins himself,
                                   // status in DS:10 until the Return, seg2:0A2F / 0CF9;
                                   // 60: Flugzeug's field action waits for the Return
                                   // posted after the flight, seg3:3361 -> seg2:0BC3;
                                   // 61: the computer's card shop plan ends at an entry
                                   // seg3:4266 cannot list: nothing listed, or a purchase
                                   // seg3:420D finds only at index 0, seg3:42C5 / 42F3;
                                   // 62: blocked cards only before the spin, seg2:0B08
                                   // from seg4:0934; the town dialog's card window and
                                   // its property cards have no such test, seg1:54C1;
                                   // 63: a human reversing on reaching the last field
                                   // passes it with the horn check, seg2:1E61 / 1F81)

// FNV-1a over the board and town records, so a save is only loaded with the data
// it was written for.
uint64_t dataFingerprint(const Board& board, const std::vector<Town>& towns);

class SaveCodec {
public:
    // The complete simulation state as text (messages and derived data excluded).
    static std::string encode(const Game& game);
    // Validates everything first; on failure `game` is unchanged and `error` says why.
    // Random::Session keeps the game's running random generator, as rally.exe does when
    // it loads a game: its saves do not contain the C runtime's seed DS:838E, which is
    // seeded once at program start (seg5:0029 -> seg1:02A9) and runs on (round 130).
    // Restore (the default) is for exact copies: a new game, taking a roll back.
    enum class Random { Restore, Session };
    static bool decode(Game& game, const std::string& text, std::string& error, Random random = Random::Restore);
    // The edition id a save (or the beginning of one) belongs to, without decoding it:
    // "de-retail" for formats 1-7 (no edition record, only the German edition wrote
    // them), the `edition` record from format 8 on; empty when `text` is no save of a
    // supported format or the record is missing (decode then says why).
    static std::string editionOf(const std::string& text);
};

// Writes atomically and durably: a temporary file in the same directory is written and
// fsync'ed, renamed over `path`, then the directory is fsync'ed. A failure before the
// rename removes the temporary file and leaves the old file untouched.
bool writeSaveFile(const std::string& path, const std::string& text, std::string& error);
// The same with the sync call given (::fsync; tests inject a failing one). It receives a
// file descriptor of the temporary file and then of the directory and returns 0 on success.
using FileSync = int (*)(int descriptor);
bool writeFileAtomic(const std::string& path, const std::string& text, std::string& error, FileSync sync);
// fsync of a directory after a rename inside it (filesystems that cannot sync a
// directory, EINVAL, count as success).
bool syncDirectory(const std::string& directory, std::string& error, FileSync sync);
// Refuses files above 1 MB (real saves are about 23 KB).
bool readSaveFile(const std::string& path, std::string& text, std::string& error);

} // namespace dtvr
