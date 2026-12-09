// SPDX-License-Identifier: GPL-3.0-only
// The sprites of the map window's WinG bitmap (seg2:1846 vehicles, Dr. Drago, the route
// arrows, event records) and the Nägel compass, which copies that bitmap (seg3:2517).
#include "game_screen.hpp"

#include "scene.hpp"
#include "vehicle_anim.hpp"
#include "worldmap.hpp"

#include <algorithm>

namespace dtvr {

void GameScreen::drawMapSprites(const SDL_Rect& target, SDL_Point origin, int z) {
    // Vehicles (seg2:1846): frame of the facing's animation (table DS:1994, mode 1:
    // <letter>UP / R / DOWN / L 1-4, six passes per frame), entered into the sprite list at
    // (+0x16, +0x18 - +0x2E + 2) (+0x2E: the boat counter, 0 on land); seg2:3EB0
    // moves every sprite by (-16, -16) before seg2:1A91 draws it minus the origin.
    static const char* kFacing[5] = {"", "UP", "R", "DOWN", "L"};
    // The frames follow AnimationTempo; ComputerTempo only speeds the drive (advanceVehicles).
    const Uint32 tick = animClock_.now() / kVehicleTickMs;
    ensureDriverSprites(); // recomp: slots that came into play by a network snapshot
    SDL_RenderSetClipRect(renderer_, &target);
    // seg2:4F91: Dr. Drago below the vehicles, the blimp (form 2) above them.
    const bool dragoAbove = dragoVehicle_.form() == 2;
    drawDrago(target, origin, z, dragoVehicle_.switchSprites()); // entered inside seg2:9F61 (seg2:9934)
    if (!dragoAbove) drawDrago(target, origin, z, dragoVehicle_.sprites());
    // seg2:16C1 starts from DS:94E2, the candidate while nextPlayer asks (seg2:074E):
    // shownPlayer(), as for the portrait.
    const bool rephase = game_.masterStartSerial() > masterStartsShown_; // the Master-Rallye start
    masterStartsShown_ = game_.masterStartSerial();
    for (const int p : vehicleDrawOrder(shownPlayer())) { // DS:94E2's vehicle on top
        if (!game_.players()[size_t(p)].status) continue;
        const Field& f = board_.fields[size_t(game_.playerField(p))];
        SDL_Point at{f.x * WorldMap::kTile, f.y * WorldMap::kTile};
        if (shownField_[size_t(p)] >= 0) at = shown_[size_t(p)];
        const VehicleAir& air = air_[size_t(p)]; // seg2:2318: plane frames ?f… unless on the ground
        // Every vehicle animates on every pass, standing ones too (mode 2, src/vehicle_anim.hpp).
        int facing = std::clamp(game_.facing(p), 1, 4);
        int key = VehicleAnimation::key(air.plane() ? 0 : vehicleMoving(p) ? 1 : 2, facing);
        // seg3:28ED: Tschüss / Flugzeug move nobody before the balloon (seg2:04AD sets the flier
        // down after it, seg3:2CBC), so the vehicle keeps its animation from the card's play
        // to the balloon's start (advanceBalloon takes it then); the game's new field made it
        // select the drive for one picture (round mp-net-parity11, Z4_cTschuessH).
        const Game::CarryEvent& carry = game_.carryEvent();
        const bool carryDue = carry.serial != balloonSeen_ && p == carry.player && anim_[size_t(p)].key() >= 0;
        if (balloon_.active() && p == balloonPlayer_ && balloonAnimKey_ >= 0) { // game_screen_carry.cpp
            key = balloonAnimKey_;
            facing = std::clamp(key % 8, 1, 4);
        } else if (carryDue) {
            key = anim_[size_t(p)].key();
            facing = std::clamp(key % 8, 1, 4);
        }
        // RECOMP (network game): the first animation runs from pass 0 of the host's clock, not
        // from this window's first frame, so every machine draws the same frame.
        if (frameClock_ && anim_[size_t(p)].key() < 0) anim_[size_t(p)].select(key, 0);
        if (rephase) anim_[size_t(p)].rephase(key, tick, 4 - p); // seg2:5E55-5E7D: +0x1E = 4 - slot
        else anim_[size_t(p)].select(key, tick);
        if (hostAnims_ && (*hostAnims_)[size_t(p)].key == anim_[size_t(p)].key()) // RECOMP: a client
            anim_[size_t(p)].adopt((*hostAnims_)[size_t(p)]);
        const int frameNo = anim_[size_t(p)].frame(tick) + 1;
        const std::string name = std::string(1, kPortraitLetters[p]) + (air.plane() ? "F" : "")
                                 + kFacing[facing] + std::to_string(frameNo);
        SDL_Texture* vehicle = sprite(name);
        if (!vehicle) continue;
        int w = 0, h = 0;
        SDL_QueryTexture(vehicle, nullptr, nullptr, &w, &h);
        const SDL_Rect box{target.x + (at.x - origin.x - kSpriteShift) * z,
                           target.y + (at.y + 2 - air.height - origin.y - kSpriteShift) * z, w * z, h * z};
        SDL_RenderCopy(renderer_, vehicle, nullptr, &box);
        // seg2:18A3: flag 1 unless +0x40 bit 0x10 (seg3:2B88, carried by the balloon): the
        // foreground over it.
        if (!(balloon_.carried() && p == balloonPlayer_))
            foreground_.overlay(renderer_, SDL_Rect{at.x - kSpriteShift, at.y + 2 - air.height - kSpriteShift, w, h},
                            target, z);
    }
    if (dragoAbove) drawDrago(target, origin, z, dragoVehicle_.sprites());
    drawRouteArrows(target, origin, z); // seg2:4F7D: seg2:4AD8 after the vehicles and Dr. Drago
    drawBalloon(target, origin, z);     // seg3:2A6A / 2BDC after seg2:4F7D
    if (eventSceneActive(sceneNow())) { // seg8:6E81: the record's frame at its position
        const size_t pass = size_t((sceneNow() - sceneStart_) / kSceneStepMs);
        const SceneStep& step = sceneSteps_[std::min(pass, sceneSteps_.size() - 1)];
        auto& frames = sceneFrames_[scene_->file];
        const auto it = step.frame ? frames.find(upperAscii(step.frame)) : frames.end();
        if (SDL_Texture* frame = it != frames.end() ? it->second.get(dac_) : nullptr) {
            int w = 0, h = 0;
            SDL_QueryTexture(frame, nullptr, nullptr, &w, &h);
            for (const ScenePoint& at : step.at) {
                // The records go through the same sprite list: (-16, -16) as well.
                const SDL_Rect box{target.x + (at.x - kSpriteShift - origin.x) * z,
                                   target.y + (at.y - kSpriteShift - origin.y) * z, w * z, h * z};
                SDL_RenderCopy(renderer_, frame, nullptr, &box);
            }
        }
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
}

std::array<VehicleAnimState, kPlayerSlots> GameScreen::vehicleAnimations() const {
    std::array<VehicleAnimState, kPlayerSlots> s;
    for (size_t p = 0; p < s.size(); ++p) s[p] = anim_[p].state();
    return s;
}

// The Nägel window's WM_PAINT (seg3:24AD) stretches 0x60 x 0x60 pixels of the map DIB
// (WinGStretchBlt from DS:A7B2, seg3:250A..255B) from (player +0x16 / +0x18 - origin * 16
// - 0x28) into (0x19, 0x19, 0xC0, 0xC0). The DIB holds the viewport's world area at zoom
// 0 scale (the map paint stretches it at zoom 1, seg6:2639..26A2) with everything the last
// pass drew into it: world, vehicles, Dr. Drago, route arrows, event records; the rest of
// it is black (PATBLT BLACKNESS, seg6:171E). A selection change invalidates only the two
// triangles (seg3:21D6..222D, outside the compass), so the compass keeps the first paint:
// the rebuild captures it once, in the first frame the window is open.
void GameScreen::captureCompass(const SDL_Rect& source, SDL_Point origin) {
    const int p = game_.currentPlayer(); // DS:94E2
    if (p < 0 || !viewTexture_) return;
    const Field& f = board_.fields[size_t(game_.playerField(p))];
    SDL_Point at{f.x * WorldMap::kTile, f.y * WorldMap::kTile};
    if (shownField_[size_t(p)] >= 0) at = shown_[size_t(p)]; // the vehicle's +0x16 / +0x18
    compass_.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 0x60, 0x60));
    if (!compass_) return;
    SDL_Texture* previous = SDL_GetRenderTarget(renderer_);
    float scaleX = 1, scaleY = 1;
    SDL_RenderGetScale(renderer_, &scaleX, &scaleY);
    SDL_Rect viewport{};
    SDL_RenderGetViewport(renderer_, &viewport);
    if (SDL_SetRenderTarget(renderer_, compass_.get()) != 0) {
        compass_.reset();
        return;
    }
    SDL_RenderSetScale(renderer_, 1, 1);
    SDL_RenderSetViewport(renderer_, nullptr);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    // The DIB's (0, 0) is the origin's world pixel: the view at 1:1, shifted so that the
    // compass's corner (at - 0x28) lands on (0, 0).
    const SDL_Rect view{origin.x - (at.x - 0x28), origin.y - (at.y - 0x28), source.w, source.h};
    SDL_RenderCopy(renderer_, viewTexture_.get(), nullptr, &view);
    drawMapSprites(view, origin, 1);
    SDL_SetRenderTarget(renderer_, previous);
    if (previous) { // SDL restores the window's own state; a canvas target needs it back
        SDL_RenderSetScale(renderer_, scaleX, scaleY);
        SDL_RenderSetViewport(renderer_, &viewport);
    }
    compassCaptured_ = true;
}

} // namespace dtvr
