// SPDX-License-Identifier: GPL-3.0-only
#include "dac_texture.hpp"
#include "texture_upload.hpp"

namespace dtvr {

DacTexture::DacTexture(SDL_Renderer* renderer, Surface surface) {
    if (!surface) return;
    const bool indexed = surface->format->format == SDL_PIXELFORMAT_INDEX8 && surface->format->palette;
    bool affected = false;
    if (indexed && SDL_LockSurface(surface.get()) == 0) {
        for (int y = 0; y < surface->h && !affected; ++y)
            affected = DacColours::affects(static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch,
                                           size_t(surface->w));
        SDL_UnlockSurface(surface.get());
    }
    if (!affected) {
        texture_.reset(createTexture(renderer, surface.get()));
        return;
    }
    texture_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, surface->w,
                                     surface->h));
    if (!texture_) return;
    keyed_ = SDL_GetColorKey(surface.get(), &key_) == 0;
    // SDL_CreateTextureFromSurface blends keyed pictures and copies opaque ones.
    SDL_SetTextureBlendMode(texture_.get(), keyed_ ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    argb_.resize(size_t(surface->w) * size_t(surface->h));
    indexed_ = std::move(surface);
}

void DacTexture::convert(const DacColours& dac) {
    const SDL_Palette* palette = indexed_->format->palette;
    uint32_t colours[256];
    for (int i = 0; i < 256; ++i) {
        SDL_Color c = i < palette->ncolors ? palette->colors[i] : SDL_Color{0, 0, 0, 255};
        DacColours::Rgb d;
        if (dac.colour(i, d)) c = SDL_Color{d.r, d.g, d.b, 255};
        const uint32_t alpha = keyed_ && Uint32(i) == key_ ? 0u : 0xFFu;
        colours[i] = alpha << 24 | uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b;
    }
    if (SDL_LockSurface(indexed_.get()) != 0) return;
    const int w = indexed_->w;
    for (int y = 0; y < indexed_->h; ++y) {
        const uint8_t* row = static_cast<const uint8_t*>(indexed_->pixels) + y * indexed_->pitch;
        for (int x = 0; x < w; ++x) argb_[size_t(y) * size_t(w) + size_t(x)] = colours[row[x]];
    }
    SDL_UnlockSurface(indexed_.get());
    SDL_UpdateTexture(texture_.get(), nullptr, argb_.data(), w * 4);
}

SDL_Texture* DacTexture::get(const DacColours& dac) {
    if (indexed_ && texture_ && serial_ != dac.serial()) {
        convert(dac);
        serial_ = dac.serial();
    }
    return texture_.get();
}

} // namespace dtvr
