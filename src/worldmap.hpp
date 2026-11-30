// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace dtvr {

// europe.map: two layers of 256 x 256 little-endian uint16 cells, addressed as
// ((layer * 256 + y) * 256 + x) * 2 (rally.exe seg6:26B6). Evidence: docs/formats.md.
class WorldMap {
public:
    static constexpr int kSize = 256;
    static constexpr int kLayers = 2;
    static constexpr int kTile = 16;
    static constexpr uint16_t kTileMask = 0x0FFF;
    static constexpr uint16_t kMirror = 0x4000;     // horizontal flip (seg6:2D36)
    static constexpr uint16_t kForeground = 0x8000; // drawn in a separate pass
    static constexpr uint16_t kEmptyTile = 0x1F;    // never drawn (seg6:2C40)
    static constexpr uint16_t kViewTile = 0x33;     // drawn only with [Setup] Views != 0

    explicit WorldMap(const std::vector<uint8_t>& data); // throws on wrong size
    uint16_t cell(int layer, int x, int y) const;         // 0 outside the map, as in rally.exe
    // seg6:273B: the tile number of a cell; the flag bits 0xF000 are kept. Ignored
    // outside the map.
    void setTile(int layer, int x, int y, uint16_t tile);

private:
    std::vector<uint16_t> cells_;
};

using Tile = std::array<uint8_t, WorldMap::kTile * WorldMap::kTile>; // top-down indices

// seg8:69F0, the opening of the East: every layer-1 cell (x, y < 255) holding the barrier
// tile 0x743 gets 0x722 / 0x720 at (x, y - 2) / (x, y - 1), 0x730 / 0x731 / 0x732 at
// (x .. x + 2, y) and 0x721 at (x + 1, y - 1) (seg8:6A73-6B41); one holding 0x750 gets
// 0x744 / 0x746 / 0x756 / 0x766 at (x, y - 3 .. y) (seg8:6B69-6BED). Returns the cells written.
struct OpenedCell { int x = 0, y = 0; };
std::vector<OpenedCell> openEastBarriers(WorldMap& map);

// Season directory map/<n>/ for a month counter (seg5:186A: table indexed by month % 12).
int seasonForMonth(int month);

// Splits one SBB strip (16 x 16n, top-down indices; caller provides pitch * height
// bytes) into tiles in table order:
// tile 0 is the top block, matching the pointer table built at seg5:1A39.
std::vector<Tile> splitSbb(const uint8_t* pixels, int width, int height, int pitch);

// Renders the whole map into a 4096 x 4096 index buffer using the three passes of
// seg6:28D5: layer 0 (bit 15 clear), layer 1 (bit 15 clear), layer 1 (bit 15 set).
// Index 0 is transparent in every pass; uncovered pixels keep `background`.
std::vector<uint8_t> renderWorld(const WorldMap& map, const std::vector<Tile>& tiles,
                                 bool views = true, uint8_t background = 0);
// One cell with the same three passes into an index buffer of `pitch` bytes per row
// whose (0, 0) is the cell's top-left pixel (seg6:2C0A redraws a cell).
void renderCell(const WorldMap& map, const std::vector<Tile>& tiles, bool views, int x, int y, uint8_t* out,
                int pitch, uint8_t background = 0);

// The cells seg6:27E0 redraws for a drawn sprite rectangle (x, y, w, h in world
// pixels): first cell x >> 4, count ((x & 15) + w + 15) >> 4, the same for y.
struct CellSpan { int x = 0, y = 0, columns = 0, rows = 0; };
CellSpan coveredCells(int x, int y, int w, int h);
// The foreground pass of seg6:2C0A with flags 0x8001 (seg6:28A3): layer 1, bit 15
// set, not the empty tile, the Views tile only with [Setup] Views, a loaded tile.
bool drawsForeground(uint16_t cell, bool views, size_t tileCount);
// Only that pass for one cell into an index buffer (pixels not covered stay as they are).
void renderForegroundCell(const WorldMap& map, const std::vector<Tile>& tiles, bool views, int x, int y,
                          uint8_t* out, int pitch);

} // namespace dtvr
