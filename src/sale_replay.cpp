// SPDX-License-Identifier: GPL-3.0-only
#include "sale_replay.hpp"

namespace dtvr {
namespace {

// seg1:5123-51E6: Right, Right (focus 2, the sort order), Return, Return (DS:8C4A from 1,
// set by seg1:4F63, through 2 to 0: by value), Left, Left (focus 0, Verkaufen), Return
// (the sale mode 0x12, seg1:5687), each followed by its seg6:0F60 wait.
struct OpeningKey { ForcedSaleOp::Kind kind; int wait; };
constexpr OpeningKey kOpening[] = {
    {ForcedSaleOp::Right, 400},  {ForcedSaleOp::Right, 400}, {ForcedSaleOp::Return, 900},
    {ForcedSaleOp::Return, 800}, {ForcedSaleOp::Left, 400},  {ForcedSaleOp::Left, 400},
    {ForcedSaleOp::Return, 1200},
};
constexpr int kOpeningKeys = int(sizeof kOpening / sizeof kOpening[0]);

} // namespace

void ForcedSaleReplay::start(size_t entries, const ReplayTiming& timing, uint32_t now) {
    entries_ = entries;
    timing_ = timing;
    next_ = 0;
    opening_ = 0;
    steps_ = 0;
    stage_ = Stage::Start;
    wait(passWait(32), now); // one pass of seg2:1C37 -> seg5:6D20 state 14 (seg5:70B5)
}

ForcedSaleOp ForcedSaleReplay::poll(uint32_t now, const ForcedSaleState& d) {
    using Op = ForcedSaleOp;
    for (int guard = 0; guard < 16; ++guard) {
        if (stage_ == Stage::Done || now - since_ < waitMs_) return {};
        waitMs_ = 0;
        since_ = now;
        switch (stage_) {
        case Stage::Start:
            // seg1:5102-511B: seg6:0EDE(1000) either way; an empty list then ends (5115).
            wait(pausedWait(1000), now);
            stage_ = entries_ == 0 ? Stage::End : Stage::Opening;
            break;
        case Stage::Opening: {
            const OpeningKey& k = kOpening[opening_++];
            wait(passWait(k.wait), now);
            if (opening_ == kOpeningKeys) stage_ = Stage::Entry;
            return {k.kind};
        }
        case Stage::Entry: // seg1:51EE-5269
            if (next_ >= entries_ || d.target < 0) {
                stage_ = Stage::End;
                break;
            }
            steps_ = 0; // seg1:526C
            stage_ = Stage::Rows;
            break;
        case Stage::Rows: // seg1:5271-52C7: at most count + 5 keys
            if (d.target != d.row && d.count + 5 > steps_) {
                ++steps_;
                wait(passWait(350), now); // seg1:52BC
                return {d.target > d.row ? Op::Down : Op::Up}; // seg1:528E: jle -> VK_UP
            }
            if (!(d.count + 5 > steps_)) { // seg1:52CA-52D7
                stage_ = Stage::End;
                break;
            }
            wait(passWait(600), now); // seg1:52DA
            stage_ = Stage::RowReturn;
            break;
        case Stage::RowReturn:        // seg1:52E5-52F2
            wait(passWait(700), now); // seg1:52F7
            ++next_;
            stage_ = Stage::Entry;
            return {Op::RowReturn};
        case Stage::End: // seg1:5308: seg6:0EDE(500), DestroyWindow
            wait(pausedWait(500), now);
            stage_ = Stage::Closing;
            break;
        case Stage::Closing:
            stage_ = Stage::Done;
            return {Op::Close};
        case Stage::Done:
            return {};
        }
    }
    return {};
}

} // namespace dtvr
