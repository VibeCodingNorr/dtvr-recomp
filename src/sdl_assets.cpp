// SPDX-License-Identifier: GPL-3.0-only
#include "sdl_assets.hpp"
#include "texture_upload.hpp"

#include "busy_cursor.hpp"

#include "data_paths.hpp"
#include "sbs.hpp"
#include "worldmap.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

namespace dtvr {

std::vector<uint8_t> readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Nicht lesbar: " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

namespace {
std::vector<SDL_Color>& installedPalette() {
    static std::vector<SDL_Color> palette; // the program's one DS:A130, set before any art loads
    return palette;
}
} // namespace

void setGamePalette(std::vector<SDL_Color> colours) {
    if (!colours.empty() && colours.size() != 256) throw std::invalid_argument("Spielpalette: 256 Farben erwartet");
    installedPalette() = std::move(colours);
}

const std::vector<SDL_Color>& gamePalette() { return installedPalette(); }

void applyGamePalette(SDL_Surface* surface) {
    const auto& colours = installedPalette();
    if (!surface || colours.empty() || surface->format->BitsPerPixel != 8 || !surface->format->palette) return;
    std::unique_ptr<SDL_Palette, decltype(&SDL_FreePalette)> palette(SDL_AllocPalette(256), SDL_FreePalette);
    if (!palette || SDL_SetPaletteColors(palette.get(), colours.data(), 0, 256) != 0
        || SDL_SetSurfacePalette(surface, palette.get()) != 0) // the surface keeps its own reference
        throw std::runtime_error(SDL_GetError());
}

Surface loadBmp(const fs::path& path) {
    const WaitCursorScope wait; // seg6:027F: the wait cursor while a file loads (seg6:0297)
    Surface image(SDL_LoadBMP(path.c_str()), SDL_FreeSurface);
    if (!image) throw std::runtime_error(path.string() + ": " + SDL_GetError());
    applyGamePalette(image.get()); // the raw pixels with DS:A130 (seg2:913A copies them unconverted)
    return image;
}

Surface loadWorld(const fs::path& root, int month, bool views, bool seasons, std::vector<Tile>* tilesOut) {
    return loadSeasonWorld(root, seasons ? seasonForMonth(month) : 1, views, tilesOut);
}

Surface loadSeasonWorld(const fs::path& root, int season, bool views, std::vector<Tile>* tilesOut) {
    std::vector<Tile> tiles;
    Surface palette(nullptr, SDL_FreeSurface);
    for (int part = 0;; ++part) {
        std::ostringstream name;
        name << "part" << std::setw(4) << std::setfill('0') << part << ".sbb";
        const fs::path relative = fs::path("map") / std::to_string(season) / name.str();
        const fs::path found = findCaseInsensitive(root, relative);
        const auto path = found.empty() ? root / relative : found;
        if (!fs::is_regular_file(path)) break; // the original also stops at the first missing part
        auto strip = loadBmp(path);
        if (strip->format->BitsPerPixel != 8 || !strip->format->palette || strip->h != 16 * 192)
            throw std::runtime_error("Unerwartetes SBB-Format: " + path.string());
        const auto part_tiles = splitSbb(static_cast<const uint8_t*>(strip->pixels), strip->w, strip->h, strip->pitch);
        tiles.insert(tiles.end(), part_tiles.begin(), part_tiles.end());
        if (!palette) palette = std::move(strip);
    }
    if (!palette) throw std::runtime_error("Keine SBB-Dateien fuer Jahreszeit " + std::to_string(season));
    const WorldMap map(readFile(findCaseInsensitive(root, "map/europe.map")));
    const auto pixels = renderWorld(map, tiles, views);
    constexpr int side = WorldMap::kSize * WorldMap::kTile;
    Surface world(SDL_CreateRGBSurfaceWithFormat(0, side, side, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
    if (!world || SDL_SetSurfacePalette(world.get(), palette->format->palette) != 0)
        throw std::runtime_error(SDL_GetError());
    for (int y = 0; y < side; ++y)
        std::copy_n(&pixels[size_t(y) * side], side, static_cast<uint8_t*>(world->pixels) + y * world->pitch);
    if (tilesOut) *tilesOut = std::move(tiles);
    return world;
}

std::string upperAscii(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

void loadSbsTextures(SDL_Renderer* renderer, const fs::path& file, const SDL_Palette* palette,
                     std::map<std::string, Texture>& into, int transparent) {
    if (file.empty() || !palette) return;
    const WaitCursorScope wait; // seg6:3E38 -> seg6:027F (seg6:0297)
    for (const SbsFrame& frame : parseSbs(readFile(file)).frames) {
        Surface surface(SDL_CreateRGBSurfaceWithFormat(0, frame.width, frame.height, 8, SDL_PIXELFORMAT_INDEX8),
                        SDL_FreeSurface);
        if (!surface) continue;
        SDL_SetSurfacePalette(surface.get(), const_cast<SDL_Palette*>(palette));
        for (int y = 0; y < frame.height; ++y)
            std::copy_n(&frame.pixels[size_t(y) * frame.width], frame.width,
                        static_cast<uint8_t*>(surface->pixels) + y * surface->pitch);
        if (transparent >= 0) SDL_SetColorKey(surface.get(), SDL_TRUE, Uint32(transparent));
        into.emplace(upperAscii(frame.name),
                     Texture(createTexture(renderer, surface.get()), SDL_DestroyTexture));
    }
}

} // namespace dtvr
