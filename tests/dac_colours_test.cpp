// SPDX-License-Identifier: GPL-3.0-only
// The DAC writes of rally.exe (water cycle 0x90..0x99 seg5:3BB9, season land
// 0x33..0x38 seg5:3CB6) recolour every picture holding those indices.
#include "busy_cursor.hpp"
#include "dac_texture.hpp"
#include "record_canvas.hpp"

#include <array>
#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static Surface indexed(std::initializer_list<uint8_t> pixels, int key = -1) {
    Surface s(SDL_CreateRGBSurfaceWithFormat(0, int(pixels.size()), 1, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
    SDL_Color colours[256];
    for (int i = 0; i < 256; ++i) colours[i] = SDL_Color{Uint8(i), Uint8(i), Uint8(i), 255}; // the file's grey ramp
    SDL_SetPaletteColors(s->format->palette, colours, 0, 256);
    int x = 0;
    for (uint8_t p : pixels) static_cast<uint8_t*>(s->pixels)[x++] = p;
    if (key >= 0) SDL_SetColorKey(s.get(), SDL_TRUE, Uint32(key));
    return s;
}

// The colour at x after drawing the texture over a blue target.
static SDL_Color shown(SDL_Renderer* r, SDL_Surface* target, SDL_Texture* t, int x) {
    SDL_SetRenderDrawColor(r, 0, 0, 255, 255);
    SDL_RenderClear(r);
    SDL_RenderCopy(r, t, nullptr, nullptr);
    SDL_RenderPresent(r);
    Uint8 cr = 0, cg = 0, cb = 0;
    SDL_GetRGB(static_cast<Uint32*>(target->pixels)[x], target->format, &cr, &cg, &cb);
    return SDL_Color{cr, cg, cb, 255};
}

int main() {
    // The state alone.
    CHECK(DacColours::affected(0x33) && DacColours::affected(0x38) && !DacColours::affected(0x39));
    CHECK(DacColours::affected(0x90) && DacColours::affected(0x99) && !DacColours::affected(0x9A));
    CHECK(!DacColours::affected(0x32) && !DacColours::affected(0x8F));
    DacColours dac;
    DacColours::Rgb c;
    CHECK(!dac.colour(0x90, c) && !dac.colour(0x33, c)); // nothing written yet: the file's colours
    const uint32_t first = dac.serial();
    std::array<DacColours::Rgb, 10> water{};
    for (int i = 0; i < 10; ++i) water[size_t(i)] = DacColours::Rgb{Uint8(10 * i), 0, 0};
    dac.setWater(water);
    CHECK(dac.serial() != first && dac.colour(0x93, c) && c.r == 30);
    const uint32_t second = dac.serial();
    dac.setWater(water); // the same colours: no change
    CHECK(dac.serial() == second);
    std::array<DacColours::Rgb, 6> ground{};
    ground[5] = DacColours::Rgb{1, 2, 3};
    dac.setGround(ground);
    CHECK(dac.serial() != second && dac.colour(0x38, c) && c.b == 3 && !dac.colour(0x39, c));

    // Textures on a software renderer.
    Surface target(SDL_CreateRGBSurfaceWithFormat(0, 3, 1, 32, SDL_PIXELFORMAT_ARGB8888), SDL_FreeSurface);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target.get());
    CHECK(r != nullptr);
    if (r) {
        DacTexture plain(r, indexed({0x10, 0x20, 0x30}));
        CHECK(!plain.follows() && plain.get(dac) != nullptr); // no affected index: a plain texture
        DacTexture water3(r, indexed({0x00, 0x93, 0x38}, 0));
        CHECK(water3.follows());
        SDL_Color s = shown(r, target.get(), water3.get(dac), 1);
        CHECK(s.r == 30 && s.g == 0 && s.b == 0);
        s = shown(r, target.get(), water3.get(dac), 2);
        CHECK(s.r == 1 && s.g == 2 && s.b == 3);
        s = shown(r, target.get(), water3.get(dac), 0); // the colour key stays transparent
        CHECK(s.r == 0 && s.g == 0 && s.b == 255);
        water[3] = DacColours::Rgb{0, 200, 0}; // the next phase
        dac.setWater(water);
        s = shown(r, target.get(), water3.get(dac), 1);
        CHECK(s.r == 0 && s.g == 200 && s.b == 0);
        DacColours none; // before any write: the file's colours
        s = shown(r, target.get(), water3.get(none), 1);
        CHECK(s.r == 0x93 && s.g == 0x93 && s.b == 0x93);
        SDL_DestroyRenderer(r);
    }
    { // ZIEL / SIEG (round scene-palette): the scene's window image shows the DAC's last
      // entries for 0x33..0x38 and 0x90..0x99 (the cycle stands still, seg5:3C56(0)).
        Surface bmp(SDL_CreateRGBSurfaceWithFormat(0, 4, 1, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
        CHECK(bmp != nullptr);
        if (bmp) {
            SDL_Color file[256];
            for (int i = 0; i < 256; ++i) file[i] = SDL_Color{Uint8(i), Uint8(i), Uint8(i), 255};
            SDL_SetPaletteColors(bmp->format->palette, file, 0, 256);
            RecordCanvas canvas(4, 1, 0);
            CHECK(canvas.setBackdrop(bmp.get()));
            DacColours dac;
            auto plain = canvas.shownPalette(&dac); // nothing written yet: the file's colours
            CHECK(plain.size() == 256 && plain[0x93].r == 0x93 && plain[0x35].r == 0x35);
            std::array<DacColours::Rgb, DacColours::kWaterCount> water{};
            water[3] = DacColours::Rgb{0, 0, 200};
            dac.setWater(water);
            std::array<DacColours::Rgb, DacColours::kGroundCount> ground{};
            ground[2] = DacColours::Rgb{250, 250, 250}; // a snowy entry 0x35
            dac.setGround(ground);
            const auto shown = canvas.shownPalette(&dac);
            CHECK(shown[0x93].b == 200 && shown[0x93].r == 0);
            CHECK(shown[0x35].r == 250);
            CHECK(shown[0x8F].r == 0x8F && shown[0x9A].r == 0x9A && shown[0x39].r == 0x39); // others stay
            CHECK(canvas.shownPalette(nullptr)[0x93].r == 0x93);
        }
    }
    { // The wait cursor around rally.exe's file loads (seg6:0297 ...): scopes nest and only
      // the outermost one restores; without a system cursor nothing changes.
        CHECK(WaitCursorScope::nesting() == 0);
        {
            const WaitCursorScope outer;
            CHECK(WaitCursorScope::nesting() == 1);
            { const WaitCursorScope inner; CHECK(WaitCursorScope::nesting() == 2); }
            CHECK(WaitCursorScope::nesting() == 1);
        }
        CHECK(WaitCursorScope::nesting() == 0);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
