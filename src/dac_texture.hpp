// SPDX-License-Identifier: GPL-3.0-only
// A texture of an 8-bit picture that follows the DAC writes of rally.exe
// (dac_colours.hpp): pictures holding an index of 0x33..0x38 or 0x90..0x99 keep
// their pixels and are converted again whenever those entries change; all others
// become a plain texture once.
#pragma once

#include "dac_colours.hpp"
#include "sdl_assets.hpp"

#include <SDL.h>

#include <vector>

namespace dtvr {

class DacTexture {
public:
    DacTexture() = default;
    // Takes an 8-bit surface (with its palette and colour key, if any); other formats
    // become a plain texture.
    DacTexture(SDL_Renderer* renderer, Surface surface);

    // The texture with the colours of `dac` (nullptr when loading failed).
    SDL_Texture* get(const DacColours& dac);
    SDL_Texture* plain() const { return texture_.get(); }
    bool follows() const { return indexed_ != nullptr; }

private:
    void convert(const DacColours& dac);

    Surface indexed_{nullptr, SDL_FreeSurface};   // kept only for affected pictures
    Texture texture_{nullptr, SDL_DestroyTexture};
    std::vector<uint32_t> argb_;
    bool keyed_ = false;
    Uint32 key_ = 0;
    uint32_t serial_ = 0;
};

} // namespace dtvr
