// SPDX-License-Identifier: GPL-3.0-only
// The FLIC window of rally.exe (seg7:62AA, procedure seg7:63E1; round 83): a card
// film butt/flc/karte<n>.flc centred on the canvas (created at (10, 10)), modal (seg6:0FB4), played
// `loops` times (DS:8D46) at the film's speed, its sound on channel 7 before
// (seg1:2D40) and stopped after (seg1:317D). Evidence in docs/formats.md "Films".
#pragma once

#include "window_border.hpp"

#include "flc.hpp"
#include "sdl_assets.hpp"

#include <SDL.h>

#include <filesystem>
#include <memory>

namespace dtvr {

class FilmView {
public:
    void setSprites(SpriteLookup sprites) { borderSprites_ = std::move(sprites); } // B1-B8
    FilmView(SDL_Renderer* renderer, const std::filesystem::path& root) : renderer_(renderer), root_(root) {}
    // Film 1-4 (karte<n>.flc); false when the file is missing or broken.
    // Centred on a canvas of this size (the FLIC window centres itself, seg7:6477).
    // `followHost` for a network client's window (followHost).
    bool start(int film, int loops, int canvasWidth, int canvasHeight, Uint32 now, bool followHost = false);
    bool active() const { return film_ != nullptr; }
    void stop() { film_.reset(); }
    // Advances by the film's speed; ends after `loops` passes (seg7:6619).
    void update(Uint32 now);
    void draw();
    // RECOMP (network game, protocol 20): the frames shown so far. rally.exe paces the film by
    // a periodic multimedia timer of the film's speed (timeSetEvent at seg7:6358, DS:8D42);
    // each WM_COMMAND 0x7EE decodes and blits one frame (seg7:6572, 65F0; that SBTIMER's
    // callback posts it per tick is not traced), so a machine's film runs on its own clock. A following client has none: it shows exactly the host's
    // frames and is ended by the host's end (GameWindow::followHostShow).
    int frames() const { return film_ ? shown_ : 0; }
    bool following() const { return film_ && following_; }
    void followHost(int hostFrames);

private:
    SpriteLookup borderSprites_;
    void upload();

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    std::unique_ptr<FlcFilm> film_;
    Texture texture_{nullptr, SDL_DestroyTexture};
    SDL_Rect box_{};
    int loops_ = 1, shown_ = 0; // frames shown so far
    bool following_ = false;    // RECOMP: a network client's window
    Uint32 nextFrame_ = 0;
};

} // namespace dtvr
