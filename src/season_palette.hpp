// SPDX-License-Identifier: GPL-3.0-only
// The season colours of the land (seg5:3CB6): rally.exe writes six VGA DAC entries
// 0x33..0x38, the grass greens of every SBB tile set, from a table of four seasons by
// fifteen latitude bands. The month selects the season, the map's vertical origin the
// band, so the north of Europe is snowy in winter while the south stays green.
// No SDL. Evidence in docs/formats.md "Season colours".
#pragma once

#include <array>
#include <cstdint>

namespace dtvr {

struct SeasonRgb { uint8_t r = 0, g = 0, b = 0; };

struct SeasonGround {
    static constexpr int kFirst = 0x33; // first DAC index (seg5:3DF0)
    static constexpr int kCount = 6;    // entries written (seg5:3DEE)
    std::array<SeasonRgb, kCount> colours{};
};

// Latitude band 0..14 of seg5:3CD2-3CEE: originY * 15 / (0x101 - ceil(viewHeight / 16)),
// originY the map's top tile row DS:9568, viewHeight the visible world height DS:94E0.
int seasonBand(int originY, int viewHeight);

// seg5:3CB6(originY, month % 12): the season of the month (DS:143E, the same twelve
// bytes as the tile directory table of seg5:187E), the band's colour pair A, B of
// DS:144A (8 bytes per band, RGB at +0 and +4, percent of the DAC maximum) and entry
// i = (A * (6 - i) + B * i) / 6 * dacMax / 100 per channel. dacMax is what seg5:39D8
// reads back as the largest DAC value (taken as 63, a 6-bit VGA DAC); the result is
// widened to 8 bits as the DAC shows it (v << 2 | v >> 4).
SeasonGround seasonGround(int month, int originY, int viewHeight);

// What rally.exe shows: with [Setup] Colorcycle seg5:3C79 passes DS:A100 % 12 and the
// current origin; without it seg5:186A calls seg5:3CB6(0x46, 6) (seg5:1932-1936).
SeasonGround mapGround(bool colorcycle, int month, int originY, int viewHeight);

} // namespace dtvr
