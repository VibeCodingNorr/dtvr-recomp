# Native save format

DTVR Recomp stores games in its own versioned text format (`src/save.cpp`),
independent of the original game's save files, as agreed in
`docs/architecture.md`. A save holds the complete simulation state, so loading it
and continuing with the same commands gives the same game as continuing the
original (verified every turn in full computer games on the original data).

## Layout

UTF-8/ASCII text, one record per line, fields separated by single spaces.
Doubles are written as C hexadecimal floating point (`%a`) for an exact round
trip. Records may appear in any order after the header; `end` closes the save.

| Record | Fields |
| --- | --- |
| `DTVR-RECOMP-SAVE` | format version (currently 10; 9 is read without `network`, 8 also without `colorcycle`, 7 also without `edition`, 6 also without `flow`, 5 also without `worth`, 4 also without `extensions`, 3 also without `stages`, 2 also without `demo`, 1 also without `risiko`); always the first line |
| `edition` | edition id of the original data (`de-retail`, `en-us-retail`; `src/edition.hpp`), written as the second line (format 8; older saves are German) |
| `rules` | rule revision of the reconstruction (`kRulesRevision`); newer ones are refused |
| `data` | 64-bit FNV-1a fingerprint of the board and town records (hex) |
| `rng` | state of the MS C random generator; loading a slot or the autosave keeps the running generator (rally.exe saves no seed, round 130), exact copies (new game, a roll taken back) restore it |
| `player` | slot, status (0 inactive, 1 human, 2 computer), flags, field (8 lines) |
| `town` | town, whole-town owner, then per entry owner, burden, landlord, months left |
| `money` | slot, cash, credit debt, monthly income, property value (8 lines) |
| `worth` | slot, the year's rent (player +0x66), count, then that many worth entries of years 0, 1, … (+0x6A; trailing zeros left out) (8 lines, format 6; older saves: 0 and none) |
| `flow` | slot, the month's cash flow (player +0x4A, double), the year's flow (+0x62, 32-bit) (8 lines, format 7; older saves: 0) |
| `drago` | holder (−1 none), form, countdown |
| `events` | turns, countdown, hold of the event trigger |
| `places` | positions in the Nessie, earthquake, volcano and rockfall lists |
| `obstacle` | slot, type, duration, cell x, y, field, direction, investor, amount (used slots only) |
| `state` | random events on, pending offer, event player, Verdoppeln, property mode, east open, yellow-field discard pending, loaded season, western property value |
| `facing` | last driving direction of the eight slots |
| `deck` | draw pointer, return pointer, then the slot at every deck position (255 = drawn) |
| `hand` | slot, then eight deck slots (255 = empty) (8 lines) |
| `calendar` | month counter, year, inflation |
| `counter` | allowance of the current move, then the directions already driven |
| `risiko` | level (0 = not running), light, tick counter, steps (format 2) |
| `demo` | 1 when a game without humans was asked to end (DS:16, format 3) |
| `stages` | total number of stages DS:A106 (format 4; older saves use the stages left) |
| `extensions` | 1 when computers also play the cards rally.exe never picks (recomp extension, format 5; older saves: 0) |
| `colorcycle` | 1 or 0, `[Setup] Colorcycle` ("Wellen und Jahreszeiten", DS:B5DC) as a rule input: off, the tile directory stays 1 and the event trigger never skips for a new season (format 9, rules revision 52; older saves: 1) |
| `name` | slot, the driver's name as hexadecimal UTF-8 bytes (valid UTF-8 without control characters, at most PLAYER's 18 characters, seg1:0BB7); one line per slot with a name (format 10). rally.exe saves the names too: seg8:AA3D writes the player block DS:56 (0x2910 bytes, 8 records of 0x522, the name at +1, read so by seg2:6361) after the 0x48-byte header (seg8:AA18), and the loader reads it back (seg8:AD2B, size check seg8:AD4D). Older saves keep the names the game has (the drivers' texts) |
| `network` | slot, the network player's name as hexadecimal UTF-8 bytes (valid UTF-8 without control characters, at most 64 bytes); one line per slot a network player played when a network game was saved at its host (format 10, recomp; none in older saves and in local games). The slot must be in play |
| `turn` | phase (0 spin, 1 drive, 2 arrived, 3 game over, 4 Risiko), current slot, stage origin, destination, stages left |
| `end` | — |

Not stored: messages, the border barrier links (derived from the map) and other
data recomputed from the original files.

## Loading

`SaveCodec::decode` parses everything into temporary values and checks ranges,
counts, duplicate records, the deck (every slot at most once) and the data
fingerprint before anything is applied; a rejected save leaves the running game
unchanged and reports the reason. Loading a slot or the autosave then runs
`Game::resumeLoaded` (rules revision 49), which repeats what rally.exe's loader
recomputes (docs/formats.md, "Loading a saved game"): the start facing of every
slot in play (seg2:5067), Dr. Drago placed anew at his holder with a fresh
countdown random(3) + 4 (seg2:9C97), the western property value when the East is
open, the month's season, and for a save in the spin phase the turn start
seg2:0407 of the current player. The stored facings, countdown and season are
therefore overwritten on such a load; exact copies (new game, a roll taken back)
keep them. The game window then applies the current `[Setup] Colorcycle`
(`Game::setColorcycle`), as rally.exe's start reads DS:B5DC from the profile and
not from the save: a loaded game continues identically while the setting is the
one it was saved with. `writeSaveFile` writes a temporary file next to
the target, fsyncs it, renames it over the target and fsyncs the directory, so an
interrupted write never replaces a good save and a completed one survives a power
loss. A failed write or file sync removes the temporary file, keeps the old file and
fails the save; a failed directory sync fails it too (the new file is then in place but
possibly not durable). Every file of user state (slots, the index, the autosave,
settings.ini, music.ini) goes through it.

Robustness (code review 2026-11-30, F1-F6): saves are user files and may be damaged or
crafted, so decode also refuses:

- a player in play (status ≠ 0) without a field on the board;
- town, property and landlord owners that are neither a player slot (0–7) nor 0xFF;
- obstacles of an unknown type, off the 256 × 256 map, or investments without an investor;
- numbers that do not fit their field (no silent narrowing), and doubles that are not
  finite or exceed ±10^15 (the inflation factor must lie in (0, 10^6]).

`readSaveFile` refuses files above 1 MB (real saves are about 23 KB). The `_ftol`
model (`ftol`, src/rules.cpp, seg10:368A) returns 0 for NaN, infinities and values
outside the 64-bit range: the low 32 bits of the x87 integer indefinite.

## Editions

A save belongs to the edition of the data it was written with (format 8, round E2):
the town names, texts and `europe.map` differ between the German and the US English
retail edition, although the rules are the same. Loading compares the `edition`
record with the running edition before the data fingerprint and refuses another
edition's save with a German message ("Dieser Spielstand gehört zu einer anderen
Ausgabe …"); the running game stays unchanged. Saves of formats 1–7 have no
`edition` record and load only with German data. A new game takes over the edition
of the running one (`PlayView::newGame`).

Since round E3 (user decision 2026-11-26) each edition keeps its saves in its own
directory (below), so no edition overwrites the other one's slots or autosave.
Foreign saves can still turn up there (copied by hand, or left over from the common
directory of rounds E2 and before). `SaveCodec::editionOf` reads a save's edition
from its beginning without decoding it (formats 1–7 count as German), and the game
window treats another edition's save as follows (recomp additions, the original
layout is kept):

- "Spiel fortsetzen" / "Continue Game" in the title menu MAIN is grayed as when no
  autosave exists. rally.exe grays the item at seg8:0DE7: it reads the profile entry
  `Save` / `AS` (DS:1864 / DS:1861) through seg5:22C0 and, for 0, calls seg6:156D,
  which sends message 0x7E9 for the menu and calls `EnableMenuItem(menu, 1,
  MF_BYPOSITION | MF_GRAYED = 0x401)` at seg6:159F (seg6:15BC enables it otherwise).
  The rebuild greys the same item (menu flag 0x01, colour 0x43) when the edition's
  directory holds no save of this edition at all, autosave or slot
  (`SaveSlots::hasContinue`; see "Continue" below). Foreign files never count.
- In the save dialog a foreign slot's description gets the other edition's mark
  (`[US] ` or `[DE] `, `EditionProfile::tag`) and is drawn in the grayed colour 0x43
  unless it is the chosen slot (white as every chosen slot).
- Loading such a slot (or continuing such an autosave) is refused by the codec as
  before and opens the message window with a recomp text in the running edition's
  language (`foreignSaveMessage`: German for the German edition, English for the US
  edition), besides the German line on stderr. Saving into a slot that holds a
  foreign save overwrites it, as any save overwrites its slot.

## Map state between games

User decision (2026-11-26, both editions): every new and every loaded game starts
from a freshly read `map/europe.map`. The US retail rally.exe does this (R seg5:182F
from seg5:186A(…, 1) and in the loader R seg8:AF67, before the East re-opening);
the German rally.exe reads the file once per program run (D seg5:1559), so tile
changes of a previous game (opened East barriers, obstacle tiles) would carry over
into the next one. The rebuild follows the retail behaviour for the German profile
too, as Blue Byte's own later fix and a documented deviation from the German
executable. The simulation never writes into its map (barrier links follow
`eastOpen`, obstacles their table, both part of the save), and a new game is handed
over by the save codec, so no map state carries over there; the game window reads
`europe.map` again for its world bitmap and the ambient animations at every new or
loaded game (`GameScreen::reloadMap`). The rules revision is unchanged.

## Compatibility

The format version changes when the layout changes; the rule revision records
which reconstruction round produced the state. Older rule revisions are accepted
as long as the layout matches; a save from a newer revision is refused.

Rule revisions with a changed sequence of random draws: 25 (East opening text),
26 (texts of the blocked card window and of the investment offer), 27 (draws at
the stage end), 28 (the year balance's draws), 29 (one more draw per player
in the year balance), 30 (order and exclusion of the next destination), 49 (the
loader's draw for Dr. Drago, seg8:B06A, and the turn start after loading), 51
(Dr. Drago's laugh random(1) before each of his messages, seg2:BB48), 52 (with
Colorcycle off the event trigger runs at the new seasons too, seg5:1929; with it
on nothing changes), 53 (Nägel spins one reel after the nails, seg3:1E42-1E50), 54 (Dr. Drago's action after the town dialog and the card
shop, seg2:15A6 / 15B8; the next destination, the announcement's draw and Dr.
Drago's placement after the destination's town dialog, seg2:141A / 1438 ff.), 55 (the
turn start seg2:0407 for every candidate of nextPlayer, sleepers too, seg2:07F4 / 0801
before the sit-out check 0806), 57 (a human's vehicle stops in front of a barrier or an
obstacle with the step counted, seg2:1EA3 / 2246; only the reversing key returns and
gives it back, seg2:2180-219A / 22E1; the horn check after the return), 58 (the
computer's route over the flag-0 graph of seg5:8B1B, crossing snow / rain / nails only
with its Schneepflug / Nägel weg cards, seg5:7328 / 8453; the card choice's distances
over the flag-1 graph without obstacle links, seg5:73F0). No
save is written while the rest of such a stop is still due (`Game::fieldFollowUpPending`)
or while the vehicle stands in front of a barrier (`Game::stoppedAtBarrier`: the format
holds fields, not road cells).
A save of an older revision loads, but continues with the current rules.

## Save slots

The game window's save dialog (round 33) writes slot `n` (0–8) to
`slot<n>.sav` in the edition's save directory, and its description to `saves.ini` in
the same directory (`[Save]`, one `Slot<n>=<description>` line per slot). The
autosave (round 35) is `as.sav` in the same directory.

When the autosave is written (`autosaveDue`, src/save_slots.cpp): rally.exe calls
seg8:A870 only from the player change nextPlayer (seg2:06FC), at seg2:0837 after the
new turn start seg2:0407 and the sit-out loop seg2:089D, and only when seg2:5C5A
reports a human as the new current player. A new game (seg4:0E76) and a loaded one
(seg4:0630, after seg8:A8DF) call seg2:0407 directly, so neither writes it for its
first turn. The game window follows this: no autosave from the start-up game that
runs behind the logo, the intro and the title (it was written while the intro
played until round autosave-startup, which made a fresh, never-played game the newest
save and "Spiel fortsetzen" loaded it instead of the user's own), none from a
menu-only start or the demo, and none for the first turn of a started or loaded
game; then one at each player change to a human. No autosave is written when the game
is quit (rally.exe writes none either): by user decision the state of the last turn
start is enough, so quitting in the middle of a turn continues from that turn's start
(or from a slot saved later, see "Continue").

Save directories (round E3, `saveDirectory` in src/save_slots.cpp), below
`$XDG_DATA_HOME/dtvr-recomp` (default `~/.local/share/dtvr-recomp`):

| Edition | Directory |
| --- | --- |
| `de-retail` | `saves` (unchanged: the common directory of rounds E2 and before) |
| `en-us-retail` | `saves-en-us-retail` |

Migration: the German edition keeps the former common directory, so existing German
saves need no action. When the US edition starts and `saves-en-us-retail` does not
exist yet, `adoptEditionSaves` copies the US slots (with their descriptions) and a US
autosave from `saves` into it, once; nothing is moved or deleted. The originals stay
in `saves`, where the German edition shows them as foreign slots (see Editions); the
user may delete them by hand. Once the directory exists it is never filled again.
Without US saves in `saves` no directory is created before the first US save.
The copy is all or nothing: it goes into `saves-en-us-retail.tmp` (a leftover of an
interrupted copy is removed first), which is renamed to `saves-en-us-retail` at the end;
after any failure the temporary directory is removed, the target stays absent and the
next start tries again (stderr says so). A file of `saves` that cannot be read (its
edition is unknown) is skipped with a note on stderr and is not retried later, so an
unreadable file never blocks the copy of the readable ones; the user can copy it by
hand once it is readable. An inaccessible `saves` directory counts as empty (no
exception, Continue grayed, slots shown as unused). The copy keeps every file's
modification time, which Continue compares (below).
Saves are user data: the installer neither hashes nor manages them.

## Continue

rally.exe: the title menu's "Spiel fortsetzen" (WM_COMMAND 1022, seg4:0B76; handler from seg4:05E4)
calls seg8:A8DF(0) at seg4:060E, which formats `%s\as.dat` (DS:7EDF) with the save
directory (DS:7E / 80) and loads that file through seg8:AC9A. It loads only the
autosave, which seg8:A870 writes at each turn start while a human plays (seg2:0837);
the slots are never considered. So after saving into a slot and quitting before the
next turn start, or after loading an older slot, the original continues from the
autosave rather than from the save written last.

Recomp deviation (user decision 2026-11-26): Continue always loads the most recent
save of the running edition, the newest of `as.sav` and `slot0.sav`–`slot8.sav` in
the edition's own directory (`SaveSlots::continueCandidates` / `loadNewest`):

- Candidates are the files whose edition record names the running edition
  (`SaveCodec::editionOf` on the file's start: formats 1–7 count as German). Another
  edition's file, a file with an unreadable or malformed header and the other
  edition's directory are never considered.
- "Newest" is the file's modification time. The format records no time of its own:
  adding one would change the layout (`kSaveFormat`) and make `SaveCodec::encode`
  depend on the clock, while `writeSaveFile` replaces a save only by renaming a
  completely written file, so its modification time is the time of the save. The
  edition copy keeps the times. Not covered: a file copied or touched by hand gets
  the time of that action.
- Equal times: the autosave first, then the lower slot.
- A candidate the codec refuses (damaged body, newer rules revision, other data) is
  skipped for the next newest; the reasons go to stderr. Without any loadable
  candidate the title stays and the running state is unchanged.
- The menu item is grayed only while there is no candidate (see Editions).

## Network games (format 10, recomp)

The host's saves of a network game (MAIN1's Spiel speichern, the autosave) carry the
`network` records: which slots network players played and their names. Loading such a
save by Spiel laden (1021) or Spiel fortsetzen (1022) asks in the message window "Als
Netzwerkspiel eröffnen?" ("Host as a network game?"). Nein, and every load in the
terminal mode, continues locally as before: the network players' slots are human slots
played at this machine. Ja opens PLAYER as the host's lobby for the loaded game
(docs/architecture.md, "Reopening a saved network game"). Saves without `network` records
load exactly as before, without the question; after Nein the game no longer counts as a
network game (its later saves have no `network` records and do not ask). Loading never
applies the name codes of
slot 7 again (they belong to a new game: seg2:6332 has its only caller at seg4:0E71; the
loader seg8:AC9A does not call it).
