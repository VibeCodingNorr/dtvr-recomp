// SPDX-License-Identifier: GPL-3.0-only
// Foreground tiles over sprites (seg2:4150 ff. -> seg6:27E0(rect, 1) -> seg6:2C0A(…, 0x8001))
// and which of Dr. Drago's frames carry the flag (seg2:B020 / B05A / B098 / B1DB).
#include "drago_vehicle.hpp"
#include "worldmap.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // seg6:27FE-283B: first cell >> 4, count ((x & 15) + w + 15) >> 4.
    {
        const CellSpan a = coveredCells(32, 48, 16, 16);
        CHECK(a.x == 2 && a.y == 3 && a.columns == 1 && a.rows == 1);
        const CellSpan b = coveredCells(20, 3, 48, 32); // a vehicle frame off the grid
        CHECK(b.x == 1 && b.y == 0 && b.columns == 4 && b.rows == 3);
        const CellSpan c = coveredCells(-16, -14, 48, 32); // left of / above the map
        CHECK(c.x == -1 && c.y == -1 && c.columns == 3 && c.rows == 3);
        CHECK(coveredCells(0, 0, 0, 16).columns == 0);
    }
    // seg6:2C0A with 0x8001: bit 15 only, not tile 0x1F, 0x33 only with Views, loaded tiles.
    {
        CHECK(drawsForeground(0x8005, true, 10));
        CHECK(!drawsForeground(0x0005, true, 10));
        CHECK(!drawsForeground(0x801F, true, 100));
        CHECK(drawsForeground(0x8033, true, 100) && !drawsForeground(0x8033, false, 100));
        CHECK(!drawsForeground(0x800A, true, 10)); // null pointer in the original table
        CHECK(drawsForeground(0xC005, true, 10));  // mirrored
    }
    // Only the foreground pass of a cell, colour key 0, mirrored with bit 14.
    {
        std::vector<uint8_t> data(size_t(WorldMap::kLayers) * WorldMap::kSize * WorldMap::kSize * 2, 0);
        auto set = [&](int layer, int x, int y, uint16_t v) {
            const size_t i = (size_t(layer) * WorldMap::kSize + size_t(y)) * WorldMap::kSize + size_t(x);
            data[i * 2] = uint8_t(v & 0xFF);
            data[i * 2 + 1] = uint8_t(v >> 8);
        };
        set(1, 3, 4, 0xC001); // foreground, mirrored, tile 1
        set(1, 5, 4, 0x0001); // layer 1 without bit 15
        const WorldMap map(data);
        std::vector<Tile> tiles(2);
        tiles[1].fill(0);
        tiles[1][0] = 7; // top-left pixel only
        std::vector<uint8_t> out(16 * 16, 9);
        renderForegroundCell(map, tiles, true, 3, 4, out.data(), 16);
        CHECK(out[15] == 7 && out[0] == 9 && out[16] == 9); // mirrored to the top-right; key 0 keeps 9
        std::vector<uint8_t> none(16 * 16, 9);
        renderForegroundCell(map, tiles, true, 5, 4, none.data(), 16);
        CHECK(none == std::vector<uint8_t>(16 * 16, 9));
    }
    // Dr. Drago's frames: bicycle and car with the flag, the blimp's figure without.
    {
        Board board;
        board.fields.resize(1);
        board.fields[0].x = 10;
        board.fields[0].y = 10;
        board.fields[0].next = {Field::kNone, Field::kNone, Field::kNone, Field::kNone};
        const DragoCellProperties land = [](int, int) { return uint16_t(0); };
        for (int form = 0; form < 3; ++form) {
            DragoVehicle v;
            v.place(form, 160, 160, 2, 0, board, land);
            const auto sprites = v.sprites();
            CHECK(!sprites.empty());
            if (!sprites.empty()) CHECK(sprites[0].foreground == (form != 2));
        }
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
