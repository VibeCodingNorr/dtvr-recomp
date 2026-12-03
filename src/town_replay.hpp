// SPDX-License-Identifier: GPL-3.0-only
// seg1:49D4, the computer's town plan played in the town dialog ESTATES (no SDL; round
// computer-town-dialog, docs/formats.md "Computers in the windows").
//
// seg1:4BDD opens ESTATES at every town stop, a computer's too (seg2:141A / 1588 call it
// without a seg2:5C02 test); for a computer (seg1:4D82 -> 5C02) it sets state 13
// (seg1:4D93) and pumps with seg2:1C37 until the window is gone (seg1:4D9B-4DB5). State 13
// (seg5:7079) plans seg5:8F01 and calls seg1:49D4 with the plan, two bytes per entry
// {header item (0 Kaufen, 1 Verkaufen, 2 Karte), value (row, or hand slot for Karte)},
// 0xFF-terminated. The executor sends the dialog the keys a human would press
// (SendMessage WM_KEYDOWN 0x100 to DS:44) and waits between them; it reads the dialog's
// state afresh before every decision, so this module asks the window for it each time.
#pragma once

#include "computer_replay.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dtvr {

// What seg1:49D4 reads of the dialog.
struct TownDialogState {
    bool tabOpen = false;      // DS:3FC2 != 0
    int activeItem = 0xFF;     // DS:3FBC: the item of the open tab (0 Kaufen, 1 Verkaufen)
    int row = 0xFF;            // DS:3FBE: the selected row (0xFF none)
    bool cardModeSet = false;  // DS:3FC6 != 0xFF: the property card's mode is set
    bool cardWindowOpen = false; // recomp: the card window seg1:54C1 opened (see kCardMissing)
};

struct TownReplayOp {
    enum Kind {
        None,       // nothing this frame (a wait runs)
        Back,       // VK_BACK (seg1:4A2A-4A37): leaves the open tab
        Header,     // DS:3FB6 = value, seg1:7272, VK_RETURN (seg1:4A54-4A69 / 4A92-4AA7)
        CardFocus,  // seg3:4161(value): SetFocus on the card (seg3:41DA)
        CardSpace,  // seg3:4161: 0x7EF / VK_SPACE to the focused card (seg3:41F0)
        CardMissing, // recomp: no card window to press in (rally.exe would wait at seg1:4ADC)
        Down,       // VK_DOWN (seg1:4B43-4B50)
        Up,         // VK_UP (seg1:4B58-4B65)
        RowReturn,  // VK_RETURN on the row (seg1:4B8E-4B9B): buy / sell as a human's Enter
        Close       // DestroyWindow (seg1:4BC9)
    } kind = None;
    int value = -1; // Header: the item; CardFocus / CardSpace: the hand slot; RowReturn: the row
};

class TownDialogReplay {
public:
    struct Entry { int item = 0; int value = 0; };
    // From the window's first pass: seg5:6D20 runs state 13 inside seg1:4D9B's pump (one
    // pass of seg2:1C37), which then calls seg1:49D4.
    void start(std::vector<Entry> plan, const ReplayTiming& timing, uint32_t now);
    void clear() { stage_ = Stage::Done; plan_.clear(); }
    bool active() const { return stage_ != Stage::Done; }
    // The next key or action once its wait has passed, else None.
    TownReplayOp poll(uint32_t now, const TownDialogState& dialog);
    // RECOMP (network client): the host's window has made the next key already; the wait
    // before it is over here too (the key comes at the host's time, not this window's).
    void expireWait() { waitMs_ = 0; }
    size_t entry() const { return next_; } // the plan entry being played

    static constexpr int kMaxRowSteps = 20; // seg1:4B22 / 4B78: cmp [bp-6], 0x14

private:
    enum class Stage { Start, Entry, HeaderReturn, AfterHeader, CardSpace, CardWait, Rows, RowReturn, Closing, Done };
    void wait(ReplayWait w, uint32_t now) { waitMs_ = replayMs(w, timing_); since_ = now; }

    std::vector<Entry> plan_;
    ReplayTiming timing_;
    Stage stage_ = Stage::Done;
    size_t next_ = 0;
    int steps_ = 0; // [bp-6]: the arrow keys of this entry
    uint32_t since_ = 0, waitMs_ = 0;
};

} // namespace dtvr
