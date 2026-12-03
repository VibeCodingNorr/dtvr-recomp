// SPDX-License-Identifier: GPL-3.0-only
// The input owner's points relative to their window (input_anchor.hpp, protocol 12): placed
// on the same window part of another machine's canvas.
#include "input_anchor.hpp"

#include <iostream>

namespace {
int failures = 0;
#define CHECK(c) do { if (!(c)) { std::cerr << __FILE__ << ":" << __LINE__ << ": " #c "\n"; ++failures; } } while (0)

dtvr::AnchorFrame frame(int width, int base) {
    dtvr::AnchorFrame f;
    f.width = width;
    f.height = 768;
    f.baseWidth = base;
    f.map = dtvr::ScreenRect{32, 32, width - 320, 704};
    f.view = dtvr::ScreenRect{40, 40, width - 336, 688};
    f.originX = 1024;
    f.originY = 1536;
    return f;
}
} // namespace

int main() {
    using namespace dtvr;
    const AnchorFrame narrow = frame(1024, 1024), wide = frame(1366, 1024);
    int x = 0, y = 0;
    // A map click: the world pixel under it, wherever the other machine's view is drawn.
    AnchoredPoint p = anchorPoint(narrow, 140, 90);
    CHECK(p.anchor == InputAnchor::Map && p.x == 1124 && p.y == 1586);
    AnchorFrame shifted = wide;
    shifted.originX = 1000;
    placePoint(shifted, p, x, y);
    CHECK(x == 40 + 124 && y == 90);
    AnchorFrame zoomed = narrow; // twice as large (the current player's zoom)
    zoomed.zoom = 2;
    placePoint(zoomed, p, x, y);
    CHECK(x == 40 + 200 && y == 40 + 100);
    CHECK(anchorPoint(zoomed, 41, 41).x == 1024); // half a world pixel rounds down
    // A window over the map (a menu, a dialog, the message): relative to the canvas centre,
    // which the windows are centred on; scaled with the original canvas width.
    AnchorFrame menu = narrow;
    menu.windowOpen = true;
    p = anchorPoint(menu, 600, 400);
    CHECK(p.anchor == InputAnchor::Centre && p.x == 88 && p.y == 16 && p.base == 1024);
    AnchorFrame wideMenu = wide;
    wideMenu.windowOpen = true;
    placePoint(wideMenu, p, x, y);
    CHECK(x == 683 + 88 && y == 400);
    AnchorFrame small = frame(640, 640); // 640 x 480 art: the window is smaller there
    small.height = 480;
    small.windowOpen = true;
    placePoint(small, p, x, y);
    CHECK(x == 320 + 55 && y == 240 + 10);
    p.x = -88;
    placePoint(small, p, x, y);
    CHECK(x == 320 - 55); // scaled towards minus infinity, the same both ways
    // The panel beside the map window: relative to the right edge.
    p = anchorPoint(narrow, 1000, 300);
    CHECK(p.anchor == InputAnchor::Right && p.x == -24 && p.y == 300);
    placePoint(wide, p, x, y);
    CHECK(x == 1366 - 24 && y == 300);
    // The steering cross: relative to its box, wherever it opened.
    AnchorFrame cross = narrow;
    cross.crossOpen = true;
    cross.cross = ScreenRect{300, 200, 64, 64};
    p = anchorPoint(cross, 310, 250);
    CHECK(p.anchor == InputAnchor::Cross && p.x == 10 && p.y == 50);
    AnchorFrame crossWide = wide;
    crossWide.crossOpen = true;
    crossWide.cross = ScreenRect{500, 100, 64, 64};
    placePoint(crossWide, p, x, y);
    CHECK(x == 510 && y == 150);
    // Canvas: as it is (the wheel's steps, keys).
    placePoint(wide, AnchoredPoint{InputAnchor::Canvas, 3, -1, 1024}, x, y);
    CHECK(x == 3 && y == -1);
    if (failures) std::cerr << failures << " failure(s)\n";
    return failures ? 1 : 0;
}
