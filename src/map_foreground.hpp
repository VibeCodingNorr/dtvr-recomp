// SPDX-License-Identifier: GPL-3.0-only
// The foreground tiles over sprites in the map window: rally.exe's sprite list
// (seg2:3EB0, loop seg2:4150-421D) draws an entry and, when its flag +0x18 is set,
// redraws the foreground pass of the cells under the drawn rectangle at once
// (seg6:27E0(rect, 1) -> seg6:2C0A(…, 0x8001)), so mountains, tree tops and the like
// cover vehicles and Dr. Drago on the ground. Evidence in docs/formats.md
// "Foreground over sprites".
#pragma once

#include "sdl_assets.hpp"
#include "worldmap.hpp"

#include <SDL.h>

#include <vector>

namespace dtvr {

class ForegroundLayer {
public:
    // The visible world area `source` (world pixels) with only the foreground pass, in
    // the current colours of `palette` (season colours and water cycle included).
    void build(SDL_Renderer* renderer, const WorldMap& map, const std::vector<Tile>& tiles, bool views,
               const SDL_Palette& palette, const SDL_Rect& source);
    // seg6:27E0(rect, 1) for a sprite drawn at world rectangle `drawn`: the covered
    // cells' foreground over it, inside the map viewport `target` at zoom z.
    void overlay(SDL_Renderer* renderer, const SDL_Rect& drawn, const SDL_Rect& target, int z) const;

private:
    Surface indexed_{nullptr, SDL_FreeSurface};
    Surface rgb_{nullptr, SDL_FreeSurface};
    Texture texture_{nullptr, SDL_DestroyTexture};
    SDL_Rect source_{};
    bool any_ = false;
};

} // namespace dtvr
