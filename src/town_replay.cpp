// SPDX-License-Identifier: GPL-3.0-only
#include "town_replay.hpp"

#include <utility>

namespace dtvr {

void TownDialogReplay::start(std::vector<Entry> plan, const ReplayTiming& timing, uint32_t now) {
    plan_ = std::move(plan);
    timing_ = timing;
    next_ = 0;
    steps_ = 0;
    stage_ = Stage::Start;
    wait(passWait(32), now); // one pass of seg2:1C37 -> seg5:6D20 state 13 (seg5:7079)
}

TownReplayOp TownDialogReplay::poll(uint32_t now, const TownDialogState& d) {
    using Op = TownReplayOp;
    for (int guard = 0; guard < 16; ++guard) {
        if (stage_ == Stage::Done || now - since_ < waitMs_) return {};
        waitMs_ = 0;
        since_ = now;
        const Entry e = next_ < plan_.size() ? plan_[next_] : Entry{};
        switch (stage_) {
        case Stage::Start:
            stage_ = Stage::Entry;
            break;
        case Stage::Entry: // seg1:49FC
            if (next_ >= plan_.size()) { // 0xFF (seg1:4A04 -> 4BB1): seg6:0EDE(1000), DestroyWindow
                wait(pausedWait(1000), now);
                stage_ = Stage::Closing;
                break;
            }
            if (d.tabOpen && e.item != d.activeItem) { // seg1:4A0C-4A26
                wait(passWait(800), now);               // seg1:4A3C
                stage_ = Stage::HeaderReturn;
                return {Op::Back, -1};
            }
            if (!d.tabOpen) {             // seg1:4A7C-4AAF
                wait(passWait(1000), now); // seg1:4AAC
                stage_ = Stage::AfterHeader;
                return {Op::Header, e.item};
            }
            stage_ = Stage::AfterHeader; // the tab of this item is open already
            break;
        case Stage::HeaderReturn:     // seg1:4A47-4A71
            wait(passWait(500), now); // seg1:4A6E
            stage_ = Stage::AfterHeader;
            return {Op::Header, e.item};
        case Stage::AfterHeader:
            if (e.item == 2) { // seg1:4ABF: Karte
                if (!d.cardWindowOpen) { // recomp: nothing to press, the entry is dropped
                    ++next_;
                    stage_ = Stage::Entry;
                    return {Op::CardMissing, e.value};
                }
                wait(passWait(1500), now); // seg3:41E2
                stage_ = Stage::CardSpace;
                return {Op::CardFocus, e.value}; // seg3:41DA
            }
            steps_ = 0; // seg1:4B07
            stage_ = Stage::Rows;
            break;
        case Stage::CardSpace:       // seg3:41EA-41F9
            wait(passWait(32), now); // seg1:4ADC-4AE8: the pump, then one pass of seg2:1C37
            stage_ = Stage::CardWait;
            return {Op::CardSpace, e.value};
        case Stage::CardWait: // seg1:4AED: until DS:3FC6 != 0xFF
            if (!d.cardModeSet && d.cardWindowOpen) {
                wait(passWait(32), now);
                break;
            }
            wait(passWait(900), now); // seg1:4AF6
            ++next_;
            stage_ = Stage::Entry;
            break;
        case Stage::Rows: // seg1:4B0C-4B75
            if (e.value != d.row && steps_ < kMaxRowSteps) {
                ++steps_;
                wait(pausedWait(250), now); // seg1:4B6A
                return {e.value > d.row ? Op::Down : Op::Up, -1}; // seg1:4B3B: jle -> VK_UP
            }
            if (steps_ >= kMaxRowSteps) { // seg1:4B78-4B80: the end, as the terminator
                next_ = plan_.size();
                stage_ = Stage::Entry;
                break;
            }
            wait(passWait(250), now); // seg1:4B86
            stage_ = Stage::RowReturn;
            break;
        case Stage::RowReturn:        // seg1:4B8E-4B9B
            wait(passWait(500), now); // seg1:4BA3
            ++next_;
            stage_ = Stage::Entry;
            return {Op::RowReturn, e.value};
        case Stage::Closing:
            stage_ = Stage::Done;
            return {Op::Close, -1};
        case Stage::Done:
            return {};
        }
    }
    return {};
}

} // namespace dtvr
