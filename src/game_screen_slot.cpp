// SPDX-License-Identifier: GPL-3.0-only
// The slot machine of a network game in the game window (recomp, round mp-net-turn2): a
// remote human's spin followed from his window's events (src/slot_timing.hpp), and this
// window's own events for the other machines.
#include "game_screen.hpp"

namespace dtvr {

SlotShow GameScreen::slotShow() const {
    if (slot_.timing().mode() == SlotTiming::Mode::Follow) return followed_.spin == seenSpin_ ? followed_ : SlotShow{seenSpin_};
    return slot_.timing().show(seenSpin_);
}

void GameScreen::followSlot(const SlotShow& show) {
    followed_ = show;
    updateSlotFollow(presentationNow()); // at once: the host's view of his reels (CancelRoll)
}

// RECOMP: a remote player's slot window (Mode::Follow) takes his window's events for this
// spin; it ends when the game has left the spin without them (taken back: at once, as
// seg2:69AD; finished: after its count), and takes this window's keys once his slot is
// played here (the host drives on for him).
void GameScreen::updateSlotFollow(Uint32 now) {
    SlotTiming& t = slot_.timing();
    if (t.mode() != SlotTiming::Mode::Follow || !slot_.active(now)) return;
    const int p = game_.currentPlayer();
    if (p >= 0 && !followSlots_[size_t(p & 7)] && !game_.isComputer(p)) {
        t.takeOver();
        return;
    }
    if (followed_.spin == seenSpin_) {
        const int taken = t.follow(followed_, now);
        if (t.reels().empty()) { // his roll taken back: the window closes with sound 7 (seg2:69AD)
            reelsPending_ = reelsSounding_ = false;
            if (sound_) {
                sound_->play(1, 7);
                sound_->stop(3);
            }
            return;
        }
        if (taken && sound_) sound_->play(1, 2); // his lever / stop key (seg2:6A97, 6AF7)
    }
    if (game_.spinSerial() == seenSpin_ && !game_.spinPending()) t.endFollow(now);
}

} // namespace dtvr
