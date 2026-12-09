// SPDX-License-Identifier: GPL-3.0-only
// Textures of decoded pictures (recomp). SDL_CreateTextureFromSurface makes a static texture;
// SDL 3.4's software renderer (under sdl2-compat) asks static textures for RLE, and once
// such a blended texture has been drawn scaled while the clip rectangle cut the scaled
// picture (the zoomed map at its edge), every later copy of it
// draws nothing: a standing vehicle vanished from one machine's map for good (round
// mp-net-vehicle-sprite, tester report pixel-parity-7 F1; reproduced by
// tests/texture_upload_test.cpp). A streaming texture never takes that path, so pictures
// that are drawn again and again go through createTexture.
#pragma once

#include <SDL.h>

namespace dtvr {

// The surface as a streaming ARGB8888 texture with what SDL_CreateTextureFromSurface
// takes from it: a colour key becomes transparency, the surface's blend mode, alpha and
// colour modulation (a colour key or an alpha channel blends). nullptr on failure.
SDL_Texture* createTexture(SDL_Renderer* renderer, SDL_Surface* surface);

} // namespace dtvr
