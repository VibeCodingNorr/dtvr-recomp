// SPDX-License-Identifier: GPL-3.0-only
// Contents of the player info panel PLINFO (seg5:61C5), SDL-free (round 22).
#pragma once

#include "game.hpp"
#include "layout.hpp"

#include <array>
#include <map>
#include <string>

namespace dtvr {

// seg6:137F: sprintf("$%li"), a minus sign moves in front of '$', then a '.'
// after every three digits: 30000 -> "$30.000", -1234567 -> "-$1.234.567".
std::string formatMoney(double value);

// DS:3936: eight rectangles (left, top, right, bottom) per resolution; 255 means
// the panel's client edge (seg5:5F88).
ScreenRect panelSlot(const ScreenLayout& layout, int slot);

struct PlayerInfo {
    std::string monthLine;   // slot 0: text 301 + month % 12, "%Fs (%d)" with year + 1
    std::string money;       // slot 1: cash of the current player
    std::string destination; // slot 2: destination town (seg2:271C(DS:A10D))
    std::array<int, 2> distance{}; // slot 3: digits of DS:22 at the player's field (99 unreachable)
    std::string stepsLabel;  // slot 4: text 201
    std::array<int, 2> steps{};    // slot 5: digits of DS:A778 - DS:9D40
    std::string fieldKind;   // slot 6: town name or text 202 + kind (DS:B632, 19 characters)
    std::string fieldIcon;   // slot 7: SBS frame BLAU / ROT / GELB / LILA for kinds 1, 2, 3, 5
};

// wsprintf of the language texts (seg6:51EA callers): %Fs / %s / %d take the next
// argument (driver name, amount formatted as formatMoney, or text).
std::string formatNotice(const std::string& pattern, const Notice& notice, const TableState& game);

// The field whose distance PLINFO's slot 3 shows (round panel-distance): seg5:6AB2 reads
// DS:22[+0x3E], and +0x3E is the last field the vehicle stood on — written when the
// drive aligns on a field (seg2:1DDE), not when a step starts — and the slot is repainted
// at that arrival (seg2:20E8) and at the departure (1E8C), so while a step is driven it
// still shows the field left. A placement writes +0x3E without a repaint (seg2:04AD at
// 0577); after Flugzeug's (seg3:3302, no seg5:607B in seg3:3277-3361) the old distance
// stays until the full repaint after the stop's town dialog (seg2:1592 / 1424 ->
// seg5:607B(-1)) or the next turn start (seg2:0462). No SDL.
class PanelDistance {
public:
    void reset() { *this = PanelDistance{}; }
    void reached(int player, int field);           // the drawn vehicle reached `field`
    // Flugzeug's balloon has set `player` down (Game::CarryEvent of the player whose turn it
    // is): his next placement is seg3:3302's, without a repaint. RECOMP (network game): every
    // window decides this by its own balloon, not by when the game's posted Return
    // (Game::flightReturnPending) was made, which a remote owner's window may answer first.
    void landed(int player);
    void placed(int player, int field); // put there directly; held after landed()
    void repaintAll();                             // seg5:607B(-1): every slot shows +0x3E again
    // The field to read DS:22 at; `live` (the game's field) until the vehicle stood anywhere.
    int field(int player, int live) const;

private:
    std::array<int, kPlayerSlots> shown_{-1, -1, -1, -1, -1, -1, -1, -1};
    std::array<int, kPlayerSlots> actual_{-1, -1, -1, -1, -1, -1, -1, -1};
    int landed_ = -1; // the player Flugzeug's balloon set down, until his placement
};

// `texts` are the language strings (id -> UTF-8). `labelField` is the field of DS:B632
// (slots 6 and 7), -1 when empty: the drive sets it to each field a vehicle reaches
// (seg2:20CF -> seg2:5AA8) and clears it when the vehicle leaves its field (seg2:1F36);
// nothing else writes it, so a player change keeps it. `player` < 0: the current player
// (DS:94E2; a message of the player change shows its candidate, Notice::candidate).
// `distanceField` >= 0: the field of slot 3 (PanelDistance), else the player's field.
PlayerInfo playerInfo(const TableState& game, const Board& board, const std::vector<Town>& towns,
                      const std::map<int, std::string>& texts, int labelField, int player = -1,
                      int distanceField = -1);

} // namespace dtvr
