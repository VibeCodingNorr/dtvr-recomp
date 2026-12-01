// SPDX-License-Identifier: GPL-3.0-only
#include "shop_replay.hpp"

#include <utility>

namespace dtvr {

void CardShopReplay::start(std::vector<Entry> plan, const ReplayTiming& timing, uint32_t now) {
    plan_ = std::move(plan);
    timing_ = timing;
    next_ = 0;
    stage_ = Stage::Start;
    wait(passWait(32), now); // one pass of seg2:1C37 -> seg5:6D20 state 12 (seg5:7016)
}

void CardShopReplay::end(uint32_t now) {
    wait(passWait(400), now); // seg3:440E
    stage_ = Stage::Closing;
}

CardShopOp CardShopReplay::poll(uint32_t now, const CardShopState& d) {
    using Op = CardShopOp;
    for (int guard = 0; guard < 16; ++guard) {
        if (stage_ == Stage::Done || now - since_ < waitMs_) return {};
        waitMs_ = 0;
        since_ = now;
        const Entry e = next_ < plan_.size() ? plan_[next_] : Entry{};
        switch (stage_) {
        case Stage::Start:
            stage_ = Stage::Entry;
            if (plan_.empty()) wait(pausedWait(1000), now); // seg3:4296-42A1: an empty plan
            break;
        case Stage::Entry: // seg3:42A9
            if (next_ >= plan_.size() || d.entryIndex < 0) { // 0xFF, seg3:42CD / 42FD
                end(now);
                break;
            }
            if (d.modeOpen && e.choice != d.activeChoice) { // seg3:4304-431B
                wait(passWait(250), now);                    // seg3:4331
                stage_ = Stage::HeaderReturn;
                return {Op::Back, -1};
            }
            if (!d.modeOpen) {            // seg3:436F-43A0
                wait(passWait(250), now); // seg3:439D
                stage_ = Stage::ChooseCard;
                return {Op::Header, e.choice};
            }
            stage_ = Stage::ChooseCard; // the mode of this choice is open
            break;
        case Stage::HeaderReturn:     // seg3:433C-4364
            wait(passWait(250), now); // seg3:4361
            stage_ = Stage::ChooseCard;
            return {Op::Header, e.choice};
        case Stage::ChooseCard:       // seg3:43A8-43D8: seg3:420D in the mode's list
            wait(passWait(250), now); // seg3:43DD
            stage_ = Stage::CardReturn;
            return {Op::Card, d.entryIndex < 0 ? 0 : d.entryIndex};
        case Stage::CardReturn:         // seg3:43E8-43F5
            wait(pausedWait(500), now); // seg3:43FA
            ++next_;
            stage_ = Stage::Entry;
            return {Op::CardReturn, -1};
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
