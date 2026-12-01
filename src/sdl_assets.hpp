// SPDX-License-Identifier: GPL-3.0-only
// Loading original art from the user's installation with SDL (viewer and game
// window share these helpers).
#pragma once

#include "data_paths.hpp" // findCaseInsensitive
#include "worldmap.hpp"

#include <SDL.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace dtvr {

using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

std::vector<uint8_t> readFile(const std::filesystem::path& path);

// The game palette (round pal-palette): rally.exe builds its one logical palette DS:A130
// and the colour table of its WinG DIB header DS:A2AC / A2D4 from the language file's
// `PAL` (seg5:2C33, at start-up before the logo) and copies every picture's pixels raw
// into those DIBs; no picture's own colour table, nor a film's colour chunk, reaches the
// screen (docs/formats.md "The game palette"). The game window installs it once before it
// loads any art; then loadBmp gives every 8-bit picture these 256 colours. Empty (the
// viewer, tests): the files' own tables.
void setGamePalette(std::vector<SDL_Color> colours);
const std::vector<SDL_Color>& gamePalette();
// Gives an 8-bit surface the game palette when one is installed (loadBmp does this).
void applyGamePalette(SDL_Surface* surface);
Surface loadBmp(const std::filesystem::path& path);

// Composes europe.map from the season's SBB tiles as rally.exe does (loader
// seg5:186A, cell lookup seg6:26B6, draw passes seg6:28D5); 8-bit with the SBB palette.
// `seasons` false: [Setup] Colorcycle off fixes the tile directory to 1 (seg5:1929).
// `tiles` (optional) receives the season's tiles for redrawing single cells.
Surface loadWorld(const std::filesystem::path& root, int month, bool views, bool seasons = true,
                  std::vector<Tile>* tiles = nullptr);
// The same for the tile directory map/<season> (DS:2CA) itself.
Surface loadSeasonWorld(const std::filesystem::path& root, int season, bool views, std::vector<Tile>* tiles = nullptr);

// The frames of an SBS file as textures keyed by their upper-case names (rally.exe
// looks frames up without regard to case, seg6:406D), colours from `palette`,
// `transparent` as the colour key (0 for the game's sets, 0xFF for the finish and
// victory scenes, -1 for none: opaque frames). Frames already in `into` are kept.
void loadSbsTextures(SDL_Renderer* renderer, const std::filesystem::path& file, const SDL_Palette* palette,
                     std::map<std::string, Texture>& into, int transparent = 0);
std::string upperAscii(std::string s);

} // namespace dtvr
