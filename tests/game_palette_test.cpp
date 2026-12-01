// SPDX-License-Identifier: GPL-3.0-only
// The game palette (round pal-palette): rally.exe draws every picture's raw pixels with
// its one palette DS:A130 from the language file's PAL (seg5:2C33), never with the
// picture's own colour table; loadBmp gives 8-bit pictures the installed palette.
#include "sdl_assets.hpp"

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool same(const SDL_Color& a, const SDL_Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

int main() {
    const fs::path dir = fs::temp_directory_path()
                         / ("dtvr-palette-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(dir);
    const fs::path file = dir / "picture.bmp";
    { // an 8-bit picture whose table holds the BMP value of entry 16, (0x00, 0x00, 0x67)
        Surface image(SDL_CreateRGBSurfaceWithFormat(0, 4, 2, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
        const SDL_Color fileColour{0x00, 0x00, 0x67, 255};
        SDL_SetPaletteColors(image->format->palette, &fileColour, 16, 1);
        SDL_FillRect(image.get(), nullptr, 16);
        if (SDL_SaveBMP(image.get(), file.c_str()) != 0) throw std::runtime_error(SDL_GetError());
    }
    std::vector<SDL_Color> pal(256);
    for (int i = 0; i < 256; ++i) pal[size_t(i)] = SDL_Color{Uint8(i), Uint8(255 - i), Uint8(i / 2), 255};
    pal[16] = SDL_Color{0x00, 0x07, 0x67, 255}; // PAL's entry 16

    // Without an installed palette (viewer, tests) the file's table stays.
    CHECK(gamePalette().empty());
    {
        const Surface s = loadBmp(file);
        CHECK(same(s->format->palette->colors[16], SDL_Color{0x00, 0x00, 0x67, 255}));
    }
    setGamePalette(pal);
    {
        const Surface s = loadBmp(file);
        CHECK(s->format->palette->ncolors == 256);
        CHECK(same(s->format->palette->colors[16], pal[16]) && same(s->format->palette->colors[200], pal[200]));
        CHECK(static_cast<const uint8_t*>(s->pixels)[0] == 16); // the raw pixels stay
        // Each picture owns its palette: changing one (the map's water cycle) leaves others alone.
        const Surface t = loadBmp(file);
        const SDL_Color water{1, 2, 3, 255};
        SDL_SetPaletteColors(s->format->palette, &water, 0x90, 1);
        CHECK(same(t->format->palette->colors[0x90], pal[0x90]));
    }
    { // an RGB surface is not touched
        Surface rgb(SDL_CreateRGBSurfaceWithFormat(0, 2, 2, 32, SDL_PIXELFORMAT_ARGB8888), SDL_FreeSurface);
        applyGamePalette(rgb.get());
        CHECK(rgb->format->palette == nullptr);
    }
    bool threw = false;
    try { setGamePalette(std::vector<SDL_Color>(10)); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw && gamePalette().size() == 256);
    setGamePalette({});
    CHECK(gamePalette().empty());

    std::error_code error;
    fs::remove_all(dir, error);
    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("game_palette_test: OK");
    return failures != 0;
}
