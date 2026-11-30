// SPDX-License-Identifier: GPL-3.0-only
#include "worldmap.hpp"

#include <stdexcept>

namespace dtvr {

WorldMap::WorldMap(const std::vector<uint8_t>& data) {
    const size_t count = size_t(kLayers) * kSize * kSize;
    if (data.size() != count * 2)
        throw std::runtime_error("europe.map: erwartet 262144 Bytes");
    cells_.resize(count);
    for (size_t i = 0; i < count; ++i)
        cells_[i] = uint16_t(data[i * 2] | data[i * 2 + 1] << 8);
}

uint16_t WorldMap::cell(int layer, int x, int y) const {
    if (layer < 0 || layer >= kLayers || x < 0 || x >= kSize || y < 0 || y >= kSize) return 0;
    return cells_[(size_t(layer) * kSize + y) * kSize + x];
}

void WorldMap::setTile(int layer, int x, int y, uint16_t tile) {
    if (layer < 0 || layer >= kLayers || x < 0 || x >= kSize || y < 0 || y >= kSize) return;
    uint16_t& c = cells_[(size_t(layer) * kSize + y) * kSize + x];
    c = uint16_t((c & 0xF000) | (tile & kTileMask)); // seg6:27CB
}

std::vector<OpenedCell> openEastBarriers(WorldMap& map) {
    std::vector<OpenedCell> written;
    auto put = [&](uint16_t tile, int x, int y) { // seg6:273B(tile, x, y, 1)
        map.setTile(1, x, y, tile);
        if (x >= 0 && x < WorldMap::kSize && y >= 0 && y < WorldMap::kSize) written.push_back({x, y});
    };
    for (int x = 0; x < 0xFF; ++x)      // [bp-0x104], seg8:6A25
        for (int y = 0; y < 0xFF; ++y) { // [bp-0x106], seg8:6A3C
            const uint16_t tile = map.cell(1, x, y) & WorldMap::kTileMask; // seg8:6A68 / 6A70
            if (tile == 0x743) {
                put(0x722, x, y - 2);
                put(0x720, x, y - 1);
                put(0x730, x, y);
                put(0x721, x + 1, y - 1);
                put(0x731, x + 1, y);
                put(0x732, x + 2, y);
            } else if (tile == 0x750) { // seg8:6B5E / 6B69
                put(0x744, x, y - 3);
                put(0x746, x, y - 2);
                put(0x756, x, y - 1);
                put(0x766, x, y);
            }
        }
    return written;
}

int seasonForMonth(int month) {
    // Byte table built on the stack at seg5:187E..18A7, read as [bp-0xE + month % 12].
    static constexpr int table[12] = {3, 3, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3};
    return table[((month % 12) + 12) % 12];
}

std::vector<Tile> splitSbb(const uint8_t* pixels, int width, int height, int pitch) {
    if (!pixels || width != WorldMap::kTile || height <= 0 || height % WorldMap::kTile || pitch < width)
        throw std::runtime_error("SBB: unerwartete Abmessungen");
    std::vector<Tile> tiles(size_t(height / WorldMap::kTile));
    for (size_t t = 0; t < tiles.size(); ++t)
        for (int y = 0; y < WorldMap::kTile; ++y)
            for (int x = 0; x < WorldMap::kTile; ++x)
                tiles[t][size_t(y) * WorldMap::kTile + x] =
                    pixels[(t * WorldMap::kTile + y) * size_t(pitch) + x];
    return tiles;
}

std::vector<uint8_t> renderWorld(const WorldMap& map, const std::vector<Tile>& tiles,
                                 bool views, uint8_t background) {
    constexpr int T = WorldMap::kTile, side = WorldMap::kSize * T;
    std::vector<uint8_t> out(size_t(side) * side, background);
    struct Pass { int layer; bool foreground; };
    for (const Pass pass : {Pass{0, false}, Pass{1, false}, Pass{1, true}}) {
        for (int my = 0; my < WorldMap::kSize; ++my) {
            for (int mx = 0; mx < WorldMap::kSize; ++mx) {
                const uint16_t c = map.cell(pass.layer, mx, my);
                const unsigned index = c & WorldMap::kTileMask;
                if (index == WorldMap::kEmptyTile || (!views && index == WorldMap::kViewTile)) continue;
                if (bool(c & WorldMap::kForeground) != pass.foreground) continue;
                if (index >= tiles.size()) continue; // null pointer in the original table
                const bool mirror = c & WorldMap::kMirror;
                const auto& tile = tiles[index];
                for (int y = 0; y < T; ++y) {
                    uint8_t* row = &out[(size_t(my) * T + y) * side + size_t(mx) * T];
                    for (int x = 0; x < T; ++x) {
                        const uint8_t p = tile[size_t(y) * T + (mirror ? T - 1 - x : x)];
                        if (p != 0) row[x] = p;
                    }
                }
            }
        }
    }
    return out;
}

void renderCell(const WorldMap& map, const std::vector<Tile>& tiles, bool views, int x, int y, uint8_t* out,
                int pitch, uint8_t background) {
    constexpr int T = WorldMap::kTile;
    for (int py = 0; py < T; ++py) std::fill_n(out + size_t(py) * size_t(pitch), T, background);
    struct Pass { int layer; bool foreground; };
    for (const Pass pass : {Pass{0, false}, Pass{1, false}, Pass{1, true}}) {
        const uint16_t c = map.cell(pass.layer, x, y);
        const unsigned index = c & WorldMap::kTileMask;
        if (index == WorldMap::kEmptyTile || (!views && index == WorldMap::kViewTile)) continue;
        if (bool(c & WorldMap::kForeground) != pass.foreground || index >= tiles.size()) continue;
        const bool mirror = c & WorldMap::kMirror;
        const auto& tile = tiles[index];
        for (int py = 0; py < T; ++py)
            for (int px = 0; px < T; ++px) {
                const uint8_t p = tile[size_t(py) * T + (mirror ? T - 1 - px : px)];
                if (p != 0) out[size_t(py) * size_t(pitch) + size_t(px)] = p;
            }
    }
}

CellSpan coveredCells(int x, int y, int w, int h) {
    CellSpan s;
    if (w <= 0 || h <= 0) return s;
    s.x = x >> 4; // arithmetic shift as sar at seg6:285A (and 0xFFF0 at seg6:2844)
    s.y = y >> 4;
    s.columns = ((x & 15) + w + 15) >> 4; // seg6:27FE-281A
    s.rows = ((y & 15) + h + 15) >> 4;    // seg6:281D-283B
    return s;
}

bool drawsForeground(uint16_t cell, bool views, size_t tileCount) {
    const unsigned index = cell & WorldMap::kTileMask;
    if (!(cell & WorldMap::kForeground) || index == WorldMap::kEmptyTile) return false;
    if (!views && index == WorldMap::kViewTile) return false;
    return index < tileCount;
}

void renderForegroundCell(const WorldMap& map, const std::vector<Tile>& tiles, bool views, int x, int y,
                          uint8_t* out, int pitch) {
    constexpr int T = WorldMap::kTile;
    const uint16_t c = map.cell(1, x, y);
    if (!drawsForeground(c, views, tiles.size())) return;
    const bool mirror = c & WorldMap::kMirror;
    const auto& tile = tiles[c & WorldMap::kTileMask];
    for (int py = 0; py < T; ++py)
        for (int px = 0; px < T; ++px) {
            const uint8_t p = tile[size_t(py) * T + (mirror ? T - 1 - px : px)];
            if (p != 0) out[size_t(py) * size_t(pitch) + size_t(px)] = p;
        }
}

} // namespace dtvr
