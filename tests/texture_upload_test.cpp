// SPDX-License-Identifier: GPL-3.0-only
// createTexture (src/texture_upload.hpp): the same pixels as SDL_CreateTextureFromSurface,
// and still drawn after a scaled copy the clip rectangle cut (round mp-net-vehicle-sprite).
#include "texture_upload.hpp"

#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

using SurfacePtr = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
using RendererPtr = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
using TexturePtr = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

constexpr int kW = 48, kH = 32;

// An 8-bit sprite like an SBS frame: index 0 around a coloured body.
SurfacePtr sprite(bool keyed) {
    SurfacePtr s(SDL_CreateRGBSurfaceWithFormat(0, kW, kH, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
    SDL_Color colours[256];
    for (int i = 0; i < 256; ++i) colours[i] = SDL_Color{Uint8(i * 7), Uint8(255 - i), Uint8(i * 3), 255};
    SDL_SetPaletteColors(s->format->palette, colours, 0, 256);
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
            static_cast<Uint8*>(s->pixels)[y * s->pitch + x] = (x > 4 && x < 40 && y > 2) ? Uint8(10 + x + y) : 0;
    if (keyed) SDL_SetColorKey(s.get(), SDL_TRUE, 0);
    return s;
}

// The canvas after clearing it to green and copying `t` unscaled to (120, 100).
std::vector<Uint32> drawPlain(SDL_Renderer* r, SDL_Surface* canvas, SDL_Texture* t) {
    SDL_SetRenderDrawColor(r, 0, 100, 0, 255);
    SDL_RenderClear(r);
    const SDL_Rect box{120, 100, kW, kH};
    SDL_RenderCopy(r, t, nullptr, &box);
    SDL_RenderPresent(r); // the software renderer flushes into the surface
    std::vector<Uint32> px(size_t(canvas->w * canvas->h));
    for (int y = 0; y < canvas->h; ++y)
        for (int x = 0; x < canvas->w; ++x)
            px[size_t(y * canvas->w + x)] =
                *reinterpret_cast<const Uint32*>(static_cast<const Uint8*>(canvas->pixels) + y * canvas->pitch + x * 4);
    return px;
}

// The zoomed map at its edge: twice the size, cut by the clip rectangle.
void drawScaledClipped(SDL_Renderer* r, SDL_Texture* t) {
    const SDL_Rect clip{40, 40, 200, 200};
    SDL_RenderSetClipRect(r, &clip);
    const SDL_Rect box{20, 100, kW * 2, kH * 2};
    SDL_RenderCopy(r, t, nullptr, &box);
    SDL_RenderSetClipRect(r, nullptr);
    SDL_RenderPresent(r);
}

} // namespace

using dtvr::createTexture;

int main() {
    SurfacePtr canvas(SDL_CreateRGBSurfaceWithFormat(0, 256, 256, 32, SDL_PIXELFORMAT_ARGB8888), SDL_FreeSurface);
    RendererPtr renderer(canvas ? SDL_CreateSoftwareRenderer(canvas.get()) : nullptr, SDL_DestroyRenderer);
    if (!renderer) {
        std::fprintf(stderr, "no software renderer: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Renderer* r = renderer.get();
    check(createTexture(nullptr, nullptr) == nullptr, "no renderer, no texture");
    check(createTexture(r, nullptr) == nullptr, "no surface, no texture");

    for (const bool keyed : {true, false}) {
        SurfacePtr s = sprite(keyed);
        TexturePtr ours(createTexture(r, s.get()), SDL_DestroyTexture);
        TexturePtr sdl(SDL_CreateTextureFromSurface(r, s.get()), SDL_DestroyTexture);
        check(ours && sdl, "textures created");
        if (!ours || !sdl) continue;
        SDL_BlendMode mode = SDL_BLENDMODE_INVALID;
        SDL_GetTextureBlendMode(ours.get(), &mode);
        check(mode == (keyed ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE), "blend mode as the colour key asks");
        const std::vector<Uint32> reference = drawPlain(r, canvas.get(), sdl.get());
        const std::vector<Uint32> first = drawPlain(r, canvas.get(), ours.get());
        check(first == reference, keyed ? "keyed: same pixels as SDL_CreateTextureFromSurface"
                                        : "opaque: same pixels as SDL_CreateTextureFromSurface");
        drawScaledClipped(r, ours.get());
        check(drawPlain(r, canvas.get(), ours.get()) == first, "still drawn after a clipped scaled copy");
        // Diagnostic only (the SDL build decides): the static texture's behaviour.
        drawScaledClipped(r, sdl.get());
        if (drawPlain(r, canvas.get(), sdl.get()) != reference)
            std::printf("note: this SDL loses a static %s texture after a clipped scaled copy\n",
                        keyed ? "keyed" : "opaque");
    }
    if (failures) return 1;
    std::puts("texture upload: ok");
    return 0;
}
