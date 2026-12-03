// SPDX-License-Identifier: GPL-3.0-only
// The slot machine of a network game in the game window (recomp, round mp-net-turn2): a
// remote human's spin followed from his window's events (src/slot_timing.hpp), and this
// window's own events for the other machines; the host's map view at a client.
#include "game_screen.hpp"
#include "map_scroll.hpp"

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

void GameScreen::followFrame(uint32_t hostMs, uint32_t presentationMs, uint32_t sceneMs, uint32_t realMs) {
    frameHostMs_ = hostMs;
    clock_.follow(presentationMs, realMs);
    animClock_.follow(sceneMs, realMs);
}

AnchorFrame GameScreen::anchorFrame(bool windowOpen) const {
    AnchorFrame f;
    f.width = layout_.width;
    f.height = layout_.height;
    f.baseWidth = layout_.baseWidth;
    f.map = layout_.map;
    const ScreenRect client = layout_.mapClient();
    f.zoom = zoomFactor();
    f.view = ScreenRect{client.x + layout_.viewport.x, client.y + layout_.viewport.y, layout_.viewport.w / f.zoom * f.zoom,
                        layout_.viewport.h / f.zoom * f.zoom};
    const SDL_Point origin = viewOrigin();
    f.originX = origin.x;
    f.originY = origin.y;
    f.crossOpen = mouseControl_.isOpen();
    const SDL_Rect box = mouseControl_.box();
    f.cross = ScreenRect{box.x, box.y, box.w, box.h};
    f.windowOpen = windowOpen;
    return f;
}

GameScreen::MapView GameScreen::mapView() const {
    const int p = game_.currentPlayer();
    return MapView{origin_.x, origin_.y, p >= 0 && p < kPlayerSlots && zoom_[size_t(p)]};
}

void GameScreen::followView(const MapView& view) {
    if (!originSet_) return; // the window centres first (its own start)
    const int p = game_.currentPlayer();
    if (p >= 0 && p < kPlayerSlots) zoom_[size_t(p)] = view.zoom;
    origin_ = clampOrigin(TilePoint{view.x, view.y}, viewSize());
}

} // namespace dtvr
