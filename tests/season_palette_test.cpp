// SPDX-License-Identifier: GPL-3.0-only
// The season colours of the land (seg5:3CB6): band, table and the Colorcycle switch.
#include "season_palette.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool equal(const SeasonGround& a, const SeasonGround& b) {
    for (size_t i = 0; i < a.colours.size(); ++i)
        if (a.colours[i].r != b.colours[i].r || a.colours[i].g != b.colours[i].g || a.colours[i].b != b.colours[i].b)
            return false;
    return true;
}

static bool is(const SeasonRgb& c, int r, int g, int b) { return c.r == r && c.g == g && c.b == b; }

int main() {
    // seg5:3CD2-3CEE: y * 15 / (0x101 - ceil(h / 16)); 384 pixels are 24 rows.
    CHECK(seasonBand(0, 384) == 0);
    CHECK(seasonBand(70, 384) == 4);   // 1050 / 233
    CHECK(seasonBand(232, 384) == 14); // the lowest origin seg6:2B19 allows
    CHECK(seasonBand(70, 385) == 4);   // 25 rows: 1050 / 232
    CHECK(seasonBand(1000, 384) == 14); // outside the clamped range: guarded
    CHECK(seasonBand(-5, 384) == 0);

    // January (DS:A100 = 0 at a new game, seg4:0DEE memset) is winter: the northern
    // band 0 pair (84, 98, 95) / (42, 55, 53) in percent of DAC 63, widened to 8 bits.
    const SeasonGround winter = seasonGround(0, 0, 384);
    CHECK(SeasonGround::kFirst == 0x33 && SeasonGround::kCount == 6);
    CHECK(is(winter.colours[0], 211, 247, 239)); // 52, 61, 59 on the DAC
    CHECK(is(winter.colours[5], 121, 158, 150)); // (A + 5B) / 6 = 49, 62, 60 -> 30, 39, 37
    // The month counter runs on: month 12 is January again.
    CHECK(equal(seasonGround(12, 0, 384), winter));
    CHECK(equal(seasonGround(1, 0, 384), winter));  // February: season 3
    CHECK(!equal(seasonGround(2, 0, 384), winter)); // March: season 0

    // Summer, band 7: entry 0x33 = (48, 59, 0) -> 30, 37, 0 on the DAC, the grass green
    // the SBB tile sets store at that index ((123, 151, 0) there).
    CHECK(is(seasonGround(6, 7 * 233 / 15 + 1, 384).colours[0], 121, 150, 0));

    // The southernmost band is the same in all four seasons.
    CHECK(equal(seasonGround(0, 232, 384), seasonGround(6, 232, 384)));
    CHECK(equal(seasonGround(3, 232, 384), seasonGround(9, 232, 384)));

    // Colorcycle on: seg5:3C79 with the month and origin; off: seg5:3CB6(0x46, 6).
    CHECK(equal(mapGround(true, 0, 10, 384), seasonGround(0, 10, 384)));
    CHECK(equal(mapGround(false, 0, 10, 384), seasonGround(6, 0x46, 384)));
    CHECK(equal(mapGround(false, 11, 200, 384), seasonGround(6, 0x46, 384)));

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
