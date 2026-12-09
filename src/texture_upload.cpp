// SPDX-License-Identifier: GPL-3.0-only
#include "texture_upload.hpp"

#include <memory>

namespace dtvr {

SDL_Texture* createTexture(SDL_Renderer* renderer, SDL_Surface* surface) {
    if (!renderer || !surface) return nullptr;
    Uint32 key = 0;
    const bool keyed = SDL_GetColorKey(surface, &key) == 0;
    SDL_BlendMode mode = SDL_BLENDMODE_NONE;
    SDL_GetSurfaceBlendMode(surface, &mode);
    if (keyed || surface->format->Amask) mode = mode == SDL_BLENDMODE_NONE ? SDL_BLENDMODE_BLEND : mode;
    Uint8 alpha = 255, r = 255, g = 255, b = 255;
    SDL_GetSurfaceAlphaMod(surface, &alpha);
    SDL_GetSurfaceColorMod(surface, &r, &g, &b);
    // The conversion turns colour-key pixels into alpha 0 (ARGB8888 holds alpha).
    const std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> argb(
        SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_ARGB8888, 0), SDL_FreeSurface);
    if (!argb) return nullptr;
    SDL_Texture* texture =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, argb->w, argb->h);
    if (!texture) return nullptr;
    if (SDL_UpdateTexture(texture, nullptr, argb->pixels, argb->pitch) != 0) {
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    SDL_SetTextureBlendMode(texture, mode);
    SDL_SetTextureAlphaMod(texture, alpha);
    SDL_SetTextureColorMod(texture, r, g, b);
    return texture;
}

} // namespace dtvr
