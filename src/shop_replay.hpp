// SPDX-License-Identifier: GPL-3.0-only
// seg3:4266, the computer's card shop plan played in the card shop (no SDL; round
// computer-card-shop, docs/formats.md "Computers in the windows").
//
// seg2:15AE calls seg3:4437 at every card field stop without a seg2:5C02 test; for a
// computer (seg3:45D3 -> 5C02) it sets state 12 (seg3:45E4) and pumps with seg2:1C37 until
// the window is gone (seg3:45EC-4602). State 12 (seg5:7016) plans the sales (seg5:7D85)
// and purchases (seg5:7E4F), two bytes per entry {choice 0 Kaufen / 1 Verkaufen, card
// type}, 0xFF-terminated (seg5:7065), and calls seg3:4266 with them. The executor sends the
// shop keys (SendMessage WM_KEYDOWN to DS:94D6), sets the header choice DS:9C9A and the
// chosen card DS:A0EA directly, and waits; it reads the shop's state before each entry.
#pragma once

#include "computer_replay.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dtvr {

// What seg3:4266 reads of the shop and the game.
struct CardShopState {
    bool modeOpen = false;  // DS:9C82 != 0
    int activeChoice = 0xFF; // DS:3FBC: the choice of the open mode (seg3:473A / 4792)
    // The checks of seg3:42C5-4301 and the card of seg3:43C1 for the entry being played:
    // -1 when the plan ends there (seg3:5813 lists nothing, or a purchase seg3:420D does
    // not find at an index other than 0), else seg3:420D's index (Game::computerShopIndex).
    int entryIndex = -1;
};

struct CardShopOp {
    enum Kind {
        None,      // a wait runs
        Back,      // VK_BACK (seg3:431F-432C): leaves the open mode
        Header,    // DS:9C9A = value, seg3:5231, VK_RETURN (seg3:4347-435C / 4383-4398)
        Card,      // DS:A0EA = value with seg3:517A / 553C (seg3:43A8-43D8)
        CardReturn, // VK_RETURN (seg3:43E8-43F5): buy or sell as a human's Enter
        Close      // DestroyWindow (seg3:4423)
    } kind = None;
    int value = -1;
};

class CardShopReplay {
public:
    struct Entry { int choice = 0; int type = 0; };
    // From the window's first pass: seg5:6D20 runs state 12 inside seg3:45EC's pump.
    void start(std::vector<Entry> plan, const ReplayTiming& timing, uint32_t now);
    void clear() { stage_ = Stage::Done; plan_.clear(); }
    bool active() const { return stage_ != Stage::Done; }
    CardShopOp poll(uint32_t now, const CardShopState& shop);
    // RECOMP (network client): the host's window has made the next key already; the wait
    // before it is over here too (the key comes at the host's time, not this window's).
    void expireWait() { waitMs_ = 0; }
    size_t entry() const { return next_; } // the plan entry being played

private:
    enum class Stage { Start, Entry, HeaderReturn, ChooseCard, CardReturn, Closing, Done };
    void wait(ReplayWait w, uint32_t now) { waitMs_ = replayMs(w, timing_); since_ = now; }
    void end(uint32_t now); // seg3:440B: seg6:0F60(400), then DestroyWindow

    std::vector<Entry> plan_;
    ReplayTiming timing_;
    Stage stage_ = Stage::Done;
    size_t next_ = 0;
    uint32_t since_ = 0, waitMs_ = 0;
};

} // namespace dtvr
