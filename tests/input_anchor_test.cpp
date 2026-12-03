// SPDX-License-Identifier: GPL-3.0-only
// The input owner's points relative to their window (input_anchor.hpp, protocol 13): placed
// on the same control of the same window of another machine's canvas.
#include "input_anchor.hpp"

#include <iostream>

namespace {
int failures = 0;
#define CHECK(c) do { if (!(c)) { std::cerr << __FILE__ << ":" << __LINE__ << ": " #c "\n"; ++failures; } } while (0)

dtvr::AnchorFrame frame(int width, int base, int height) {
    dtvr::AnchorFrame f;
    f.width = width;
    f.height = height;
    f.baseWidth = base;
    f.map = dtvr::ScreenRect{32, 32, width - 320, height - 64};
    f.client = dtvr::ScreenRect{40, 40, width - 336, height - 80};
    f.view = f.client;
    f.originX = 1024;
    f.originY = 1536;
    return f;
}

// The same window centred on two canvases.
dtvr::AnchorFrame centred(dtvr::AnchorFrame f, dtvr::InputWindow window, int w, int h) {
    f.window = window;
    f.frame = dtvr::ScreenRect{(f.width - w) / 2, (f.height - h) / 2, w, h};
    return f;
}

bool inside(const dtvr::ScreenRect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
} // namespace

int main() {
    using namespace dtvr;
    const AnchorFrame big = frame(1024, 1024, 768), wide = frame(1366, 1024, 768), small = frame(640, 640, 480);
    int x = 0, y = 0;
    // A map click: the world pixel under it, wherever the other machine's view is drawn.
    AnchoredPoint p = anchorPoint(big, 140, 90);
    CHECK(p.anchor == InputAnchor::Map && p.x == 1124 && p.y == 1586);
    AnchorFrame shifted = wide;
    shifted.originX = 1000;
    placePoint(shifted, p, x, y);
    CHECK(x == 40 + 124 && y == 90);
    AnchorFrame zoomed = big; // twice as large (the current player's zoom)
    zoomed.zoom = 2;
    placePoint(zoomed, p, x, y);
    CHECK(x == 40 + 200 && y == 40 + 100);
    CHECK(anchorPoint(zoomed, 41, 41).x == 1024); // half a world pixel rounds down
    // A click in the map client beside the drawn view (viewport margin) stays beside it.
    AnchorFrame margin = big;
    margin.view = ScreenRect{48, 48, margin.client.w - 16, margin.client.h - 16};
    p = anchorPoint(margin, 42, 42);
    CHECK(p.anchor == InputAnchor::Map && p.x == 1018);
    placePoint(margin, p, x, y);
    CHECK(x == 42 && y == 42);

    // A fixed-size window (the menu, 0xC0 wide at every resolution): the same pixel of it,
    // so the same row, on a 640, a 1024 and a widescreen canvas.
    const AnchorFrame menuBig = centred(big, InputWindow::Menu, 0xC0, 160);
    const AnchorFrame menuSmall = centred(small, InputWindow::Menu, 0xC0, 160);
    p = anchorPoint(menuBig, menuBig.frame.x + 10, menuBig.frame.y + 70);
    CHECK(p.anchor == InputAnchor::Window && p.window == InputWindow::Menu && p.x == 10 && p.y == 70 && p.w == 0xC0);
    placePoint(menuSmall, p, x, y);
    CHECK(x == menuSmall.frame.x + 10 && y == menuSmall.frame.y + 70);
    placePoint(centred(wide, InputWindow::Menu, 0xC0, 160), p, x, y);
    CHECK(x == (1366 - 0xC0) / 2 + 10 && y == (768 - 160) / 2 + 70);
    // A point outside the window stays outside by as much (unscaled for the same size).
    p = anchorPoint(menuBig, menuBig.frame.x - 5, menuBig.frame.y - 1);
    placePoint(menuSmall, p, x, y);
    CHECK(x == menuSmall.frame.x - 5 && y == menuSmall.frame.y - 1);
    // A window whose size follows the resolution (the overview): scaled into it.
    const AnchorFrame overBig = centred(big, InputWindow::Overview, 800, 600);
    const AnchorFrame overSmall = centred(small, InputWindow::Overview, 400, 300);
    p = anchorPoint(overBig, overBig.frame.x + 799, overBig.frame.y + 1);
    placePoint(overSmall, p, x, y);
    CHECK(x == overSmall.frame.x + 399 && y == overSmall.frame.y + 0);

    // Buttons: relative to the button hit, scaled to the receiver's button of that index.
    AnchorFrame cardsBig = centred(big, InputWindow::Cards, 1024, 768);
    cardsBig.controls = {ScreenRect{100, 100, 120, 160}, ScreenRect{230, 100, 120, 160}};
    AnchorFrame cardsSmall = centred(small, InputWindow::Cards, 640, 480);
    cardsSmall.controls = {ScreenRect{60, 80, 75, 100}, ScreenRect{140, 80, 75, 100}};
    p = anchorPoint(cardsBig, 230 + 119, 100 + 159); // the second button's last pixel
    CHECK(p.anchor == InputAnchor::Control && p.control == 1 && p.x == 119 && p.y == 159 && p.w == 120);
    placePoint(cardsSmall, p, x, y);
    CHECK(inside(cardsSmall.controls[1], x, y) && x == 140 + 74 && y == 80 + 99);
    p = anchorPoint(cardsBig, 225, 50); // beside the buttons: the window (here the canvas)
    CHECK(p.anchor == InputAnchor::Window && p.window == InputWindow::Cards);
    placePoint(cardsSmall, p, x, y);
    CHECK(!inside(cardsSmall.controls[0], x, y) && !inside(cardsSmall.controls[1], x, y));
    // A control index the receiver lacks: unscaled in its window.
    p = anchorPoint(cardsBig, 231, 101);
    cardsSmall.controls.resize(1);
    placePoint(cardsSmall, p, x, y);
    CHECK(x == cardsSmall.frame.x + 1 && y == cardsSmall.frame.y + 1);

    // Umfeld: the edge strips keep their distance to their edge.
    AnchorFrame surBig = big, surSmall = small;
    surBig.window = surSmall.window = InputWindow::Surroundings;
    surBig.frame = ScreenRect{40, 40, 688, 688};
    surSmall.frame = ScreenRect{40, 40, 304, 400};
    p = anchorPoint(surBig, 40 + 688 - 10, 40 + 5);
    CHECK(p.anchor == InputAnchor::Edge && p.x == 678 && p.y == 5);
    placePoint(surSmall, p, x, y);
    CHECK(x == 40 + 304 - 10 && y == 40 + 5);
    p = anchorPoint(surBig, 40 + 300, 40 + 400); // nearer the left and the bottom edge
    placePoint(surSmall, p, x, y);
    CHECK(x == 40 + 300 && y == 40 + 400 - 288);

    // The panel beside the map window: relative to the right edge.
    p = anchorPoint(big, 1000, 300);
    CHECK(p.anchor == InputAnchor::Right && p.x == -24 && p.y == 300);
    placePoint(wide, p, x, y);
    CHECK(x == 1366 - 24 && y == 300);
    // Elsewhere without a window (above the map window): the canvas, scaled.
    p = anchorPoint(big, 512, 10);
    CHECK(p.anchor == InputAnchor::Window && p.window == InputWindow::Canvas);
    placePoint(small, p, x, y);
    CHECK(x == 320 && y == 6);
    // The steering cross: relative to its box, wherever it opened.
    AnchorFrame cross = big, crossWide = wide;
    cross.window = crossWide.window = InputWindow::Cross;
    cross.frame = ScreenRect{300, 200, 64, 64};
    crossWide.frame = ScreenRect{500, 100, 64, 64};
    p = anchorPoint(cross, 310, 250);
    CHECK(p.anchor == InputAnchor::Window && p.x == 10 && p.y == 50);
    placePoint(crossWide, p, x, y);
    CHECK(x == 510 && y == 150);
    // A window already closed here (the button-up after the down closed the message): as if
    // centred at the sender's size, not at the canvas' corner.
    p = anchorPoint(menuBig, menuBig.frame.x + 10, menuBig.frame.y + 70);
    AnchorFrame closed = small;
    closed.window = InputWindow::Menu;
    placePoint(closed, p, x, y);
    CHECK(x == menuSmall.frame.x + 10 && y == menuSmall.frame.y + 70);
    // Canvas: as it is (the wheel's steps, keys).
    AnchoredPoint raw;
    raw.x = 3;
    raw.y = -1;
    placePoint(wide, raw, x, y);
    CHECK(x == 3 && y == -1);
    if (failures) std::cerr << failures << " failure(s)\n";
    return failures ? 1 : 0;
}
