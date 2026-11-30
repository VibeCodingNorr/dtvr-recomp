// SPDX-License-Identifier: GPL-3.0-only
#include "season_palette.hpp"

#include "worldmap.hpp"

#include <algorithm>

namespace dtvr {

namespace {

constexpr int kBands = 15;
// seg5:39D8 reads all 256 DAC entries back (port 0x3C7 / 0x3C9) and returns the
// largest value: 63 on a 6-bit VGA DAC with any full-intensity palette entry. Assumed
// here; the hardware read cannot be repeated.
constexpr int kDacMax = 63;

// DS:144A: per season (0 spring, 1 summer, 2 autumn, 3 winter by the tile sets
// map/0..3) and latitude band (0 = north) the colour pair A (+0..+2) and B (+4..+6);
// bytes +3 and +7 are 0 in all 60 records.
constexpr uint8_t kPairs[4 * kBands][6] = {
    // season 0
    {55, 75, 0, 31, 52, 0}, {53, 73, 0, 30, 50, 0}, {53, 72, 0, 30, 48, 0},
    {52, 72, 0, 30, 48, 0}, {52, 70, 0, 28, 47, 0}, {50, 69, 0, 28, 45, 0},
    {50, 69, 0, 28, 45, 0}, {52, 67, 0, 28, 44, 0}, {55, 67, 0, 30, 42, 0},
    {58, 67, 0, 30, 41, 0}, {61, 67, 0, 31, 39, 0}, {64, 70, 0, 34, 39, 0},
    {70, 73, 0, 39, 39, 0}, {75, 77, 0, 39, 36, 0}, {84, 81, 0, 41, 33, 0},
    // season 1
    {52, 66, 0, 27, 44, 0}, {50, 64, 0, 27, 42, 0}, {50, 63, 0, 27, 41, 0},
    {50, 63, 0, 27, 41, 0}, {50, 61, 0, 27, 39, 0}, {48, 61, 0, 27, 39, 0},
    {48, 59, 0, 27, 38, 0}, {48, 59, 0, 27, 38, 0}, {52, 61, 0, 28, 38, 0},
    {55, 63, 0, 31, 38, 0}, {58, 66, 0, 34, 38, 0}, {61, 67, 0, 38, 38, 0},
    {66, 70, 0, 39, 36, 0}, {75, 77, 0, 39, 34, 0}, {84, 81, 0, 41, 33, 0},
    // season 2
    {61, 58, 9, 39, 39, 5}, {59, 56, 9, 38, 38, 5}, {59, 56, 9, 38, 38, 5},
    {59, 56, 9, 38, 38, 5}, {58, 55, 9, 36, 36, 5}, {58, 55, 9, 36, 36, 5},
    {58, 55, 9, 36, 36, 5}, {59, 56, 8, 36, 36, 5}, {61, 59, 8, 36, 36, 5},
    {63, 61, 6, 36, 36, 3}, {64, 64, 6, 36, 36, 3}, {67, 67, 5, 38, 36, 3},
    {70, 72, 3, 39, 34, 0}, {75, 77, 0, 39, 34, 0}, {84, 81, 0, 41, 33, 0},
    // season 3
    {84, 98, 95, 42, 55, 53}, {81, 95, 92, 39, 53, 52}, {80, 94, 89, 38, 52, 50},
    {73, 89, 83, 31, 48, 45}, {72, 88, 81, 28, 47, 42}, {70, 86, 80, 27, 45, 41},
    {70, 84, 78, 23, 44, 39}, {70, 84, 78, 23, 44, 39}, {67, 81, 73, 22, 42, 38},
    {64, 78, 70, 20, 42, 36}, {61, 75, 67, 20, 42, 36}, {48, 72, 45, 19, 41, 30},
    {52, 70, 27, 17, 41, 9}, {64, 77, 14, 30, 41, 5}, {84, 81, 0, 41, 33, 0},
};

uint8_t widen(int dac) { // a 6-bit DAC value as 8 bits
    dac = std::clamp(dac, 0, 63);
    return uint8_t(dac << 2 | dac >> 4);
}

} // namespace

int seasonBand(int originY, int viewHeight) {
    const int rows = (viewHeight + 15) >> 4;
    const int divisor = 0x101 - rows;
    if (divisor <= 0) return 0;
    // seg6:2B19 keeps the origin in [0, 0x100 - rows], so the band stays 0..14; the
    // clamp only guards a caller outside that range.
    return std::clamp(originY * kBands / divisor, 0, kBands - 1);
}

SeasonGround seasonGround(int month, int originY, int viewHeight) {
    const int season = seasonForMonth(month); // DS:143E[month % 12]
    const uint8_t* pair = kPairs[season * kBands + seasonBand(originY, viewHeight)];
    SeasonGround g;
    for (int i = 0; i < SeasonGround::kCount; ++i) {
        int c[3];
        for (int ch = 0; ch < 3; ++ch) c[ch] = (pair[ch] * (6 - i) + pair[3 + ch] * i) / 6 * kDacMax / 100;
        g.colours[size_t(i)] = SeasonRgb{widen(c[0]), widen(c[1]), widen(c[2])};
    }
    return g;
}

SeasonGround mapGround(bool colorcycle, int month, int originY, int viewHeight) {
    return colorcycle ? seasonGround(month, originY, viewHeight) : seasonGround(6, 0x46, viewHeight);
}

} // namespace dtvr
