// SPDX-License-Identifier: GPL-3.0-only
// Developer aid (recomp, --shot-every; not in rally.exe): the digest of a screenshot's pixels
// written into its stamp, so that two processes' pictures of one moment can be compared
// without saving them as BMP (docs/architecture.md "Measuring a network game"), and the
// choice which of the numbered pictures are still saved as BMP (--shot-bmp, --shot-only).
// No SDL: the window hands over the pixels it would save.
#pragma once

#include "layout.hpp"

#include <cstdint>
#include <istream>
#include <set>
#include <string>

namespace dtvr {

// 64-bit digests of a picture's RGB values (the alpha byte, which the BMP comparison drops,
// is ignored), row by row from the top: all pixels, the map window's rectangle, the column
// right of it (portrait, hand stack, player info) and every other pixel. Equal pictures give
// equal digests on every platform; a pixel changed in a region changes that region's digest
// and `all` (barring a 64-bit collision).
struct ShotDigest {
    uint64_t all = 0, map = 0, panel = 0, other = 0;
};

// `pixels`: `height` rows of `width` 32-bit 0xAARRGGBB values, `pitch` bytes apart. `map` and
// `panel` are in the picture's pixels (clipped to it); a pixel in both counts as map.
ShotDigest digestPixels(const uint32_t* pixels, int width, int height, int pitch, const ScreenRect& map,
                        const ScreenRect& panel);

// The regions of a canvas layout in a picture of `outWidth` x `outHeight` (the output may be
// scaled): the map window, and the panel column right of it over the whole height.
void digestRegions(const ScreenLayout& layout, int outWidth, int outHeight, ScreenRect& map, ScreenRect& panel);

// The stamp lines: "shot=<all>\nshotmap=<map>\nshotpanel=<panel>\nshotother=<other>\n",
// each 16 lower-case hex digits.
std::string formatDigest(const ShotDigest& digest);

// Which numbered pictures of --shot-every are saved as BMP.
enum class ShotBmp {
    Always, // every one (the default)
    Never,  // none: only the stamp with its digest
    Listed, // only the numbers of a list (--shot-only FILE)
};
// "always" / "never"; false for anything else.
bool parseShotBmp(const std::string& text, ShotBmp& mode);
// A list of picture numbers (the N of name-N.bmp): decimal numbers separated by white space or
// commas, '#' starts a comment up to the line's end. False (with `error` set) on anything else.
bool readShotList(std::istream& in, std::set<long long>& numbers, std::string& error);

} // namespace dtvr
