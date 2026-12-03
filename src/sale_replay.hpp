// SPDX-License-Identifier: GPL-3.0-only
// seg1:50D1, the computer's forced sale played in the statistics window (no SDL; round
// computer-forced-sale, docs/formats.md "Computers in the windows").
//
// seg1:4E39 -> seg1:4EA8(0) opens the statistics as the forced sale for every driver in
// debt (no seg2:5C02 test); for a computer (seg1:507A -> 5C02) it sets state 14
// (seg1:508B) and pumps with seg2:1C37 until DS:44 = 0 (seg1:5093-50A9). State 14
// (seg5:70B5) lists seg5:962A's sales, {town, entry} words in 8-byte entries, 0xFFFF-
// terminated, and calls seg1:50D1 with them. The executor first sets the window up with a
// fixed key sequence, then walks to each row and sells it with Return.
#pragma once

#include "computer_replay.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dtvr {

// What seg1:50D1 reads of the statistics.
struct ForcedSaleState {
    int row = 0xFF;  // DS:3FBE: the selected row (0xFF none)
    int count = 0;   // DS:3FC4: the rows
    int target = -1; // the row of the entry being played in DS:3FC8 (seg1:520F-525B), -1 none
};

struct ForcedSaleOp {
    enum Kind {
        None,
        Right,     // VK_RIGHT (seg1:5123 / 5140): the header focus (seg1:591B)
        Left,      // VK_LEFT (seg1:5197 / 51B4): the header focus (seg1:58EF)
        Return,    // VK_RETURN on the header (seg1:515D / 517A / 51D1, seg1:5676)
        Down,      // VK_DOWN (seg1:5295)
        Up,        // VK_UP (seg1:52AA)
        RowReturn, // VK_RETURN on the row (seg1:52E5): the sale (seg1:57A4)
        Close      // DestroyWindow (seg1:5320)
    } kind = None;
};

class ForcedSaleReplay {
public:
    void start(size_t entries, const ReplayTiming& timing, uint32_t now);
    void clear() { stage_ = Stage::Done; }
    bool active() const { return stage_ != Stage::Done; }
    ForcedSaleOp poll(uint32_t now, const ForcedSaleState& statistics);
    // RECOMP (network client): the host's window has made the next key already; the wait
    // before it is over here too (the key comes at the host's time, not this window's).
    void expireWait() { waitMs_ = 0; }
    size_t entry() const { return next_; }
    // A wait inside the window procedure's answer to the last key, before the executor's
    // own wait (seg1:5896: seg6:0F60(0x2EE) when the sale lifts the lock).
    void addWait(const ReplayWait& w) { waitMs_ += replayMs(w, timing_); }

private:
    enum class Stage { Start, Opening, Entry, Rows, RowReturn, End, Closing, Done };
    void wait(ReplayWait w, uint32_t now) { waitMs_ = replayMs(w, timing_); since_ = now; }

    size_t entries_ = 0;
    ReplayTiming timing_;
    Stage stage_ = Stage::Done;
    size_t next_ = 0;
    int opening_ = 0; // the next key of the fixed sequence
    int steps_ = 0;   // [bp-0xA]: the arrow keys of this entry
    uint32_t since_ = 0, waitMs_ = 0;
};

} // namespace dtvr
