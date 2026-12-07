// SPDX-License-Identifier: GPL-3.0-only
// The balloon of Tschüss and Flugzeug in the game window (seg3:28ED): the flight itself
// is src/carry_flight.cpp, the rules' part Game::carryAway.
#include "game_screen.hpp"

#include <algorithm>

namespace dtvr {

void GameScreen::advanceBalloon() {
    const Game::CarryEvent& e = game_.carryEvent();
    if (!balloon_.active() && e.serial != balloonSeen_) {
        balloonSeen_ = e.serial;
        const int p = e.player;
        if (p < 0 || p >= kPlayerSlots || shownField_[size_t(p)] < 0 || e.to < 0) return; // nothing drawn yet
        balloonPlayer_ = p;
        balloonTurn_ = e.turn;
        // seg2:04AD (with seg2:5067's start facing) runs only after the flight: the vehicle
        // keeps its animation +0x20 while it waits and flies, and seg2:16C1 goes on
        // advancing its frames on every pass (seg2:1941-19BD).
        balloonAnimKey_ = anim_[size_t(p)].key();
        balloonZoom_ = true; // seg3:2978: seg6:2E54(2), zoom 1
        const SDL_Point at = shown_[size_t(p)];
        origin_ = centredOrigin(at.x, at.y, viewSize()); // seg3:29E7: seg2:3216 -> seg6:3064(+0x16, +0x18)
        originSet_ = true;
        const MapViewSize size = viewSize();
        const Field& to = board_.fields[size_t(e.to)];
        balloon_.start(e.corner, CarryView{origin_.x * 16, origin_.y * 16, size.width, size.height}, to.x, to.y);
        balloonPass_ = animClock_.now() / kBalloonFrameMs;
    }
    if (!balloon_.active()) return;
    SDL_Point& at = shown_[size_t(balloonPlayer_)];
    const uint32_t pass = animClock_.now() / kBalloonFrameMs; // seg6:0CDF(20) per frame
    for (; balloonPass_ < pass && balloon_.active(); ++balloonPass_)
        balloon_.frame(at.x, at.y, air_[size_t(balloonPlayer_)].height);
    if (balloon_.active()) return;
    // seg3:2CBC: seg2:04AD sets the player down on the hidden field (the vehicle loop takes
    // the jump now), +0x40 bit 0x10 cleared, seg6:2E54(1) gives back the zoom; the origin
    // stays where it was (clamped to the larger view). Then the player change (Tschüss)
    // or the Flugzeug's town (seg5:71B3(0xB)) follows.
    balloon_.finish();
    // Flugzeug carries the player whose turn it is (seg3:326C / 3272, Game::CarryEvent::turn),
    // Tschüss another: the flier's placement next is seg3:3302's, without a PLINFO repaint.
    if (balloonPlayer_ == balloonTurn_) panelDistance_.landed(balloonPlayer_);
    balloonZoom_ = false;
    balloonPlayer_ = -1;
    balloonTurn_ = -1;
    balloonAnimKey_ = -1;
    origin_ = clampOrigin(origin_, viewSize());
}

void GameScreen::drawBalloon(const SDL_Rect& target, SDL_Point origin, int z) {
    // seg3:2A6A / 2BDC: seg2:3D9C enters frame "Ballon" (assorted.sbs) at (x, y) with the
    // foreground flag 0 after seg2:4F7D's sprites; seg2:3EB0 draws it at (-16, -16).
    if (!balloon_.active()) return;
    SDL_Texture* t = sprite("BALLON");
    if (!t) return;
    int w = 0, h = 0;
    SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
    const SDL_Rect box{target.x + (balloon_.x() - origin.x - kSpriteShift) * z,
                       target.y + (balloon_.y() - origin.y - kSpriteShift) * z, w * z, h * z};
    SDL_RenderCopy(renderer_, t, nullptr, &box);
}

} // namespace dtvr
