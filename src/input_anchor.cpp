// SPDX-License-Identifier: GPL-3.0-only
#include "input_anchor.hpp"

#include <algorithm>
#include <cstdlib>

namespace dtvr {
namespace {

bool inside(const ScreenRect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// a * num / den rounded towards minus infinity: a point inside [0, den) stays inside
// [0, num), one outside stays outside.
int32_t scaled(int32_t a, int num, int den) {
    if (den <= 0 || num == den) return a;
    const int64_t p = int64_t(a) * num;
    return int32_t(p >= 0 ? p / den : -((-p + den - 1) / den));
}

int clampSize(int v) { return std::clamp(v, 1, kMaxAnchorSize); }

// Edge: an offset in the sender's half nearer its far edge keeps its distance to that edge.
// Umfeld's scroll strips are 0x3C wide with both bounds inclusive (seg6:17C3-18A1,
// map_scroll.cpp surroundingsClickTarget), measured after WM_LBUTTONDOWN divided the client
// coordinates by DS:9C70 + 1, the zoom (seg6:17A1-17C0; game_screen.cpp handleSurroundings):
// in canvas pixels a strip is 0x3D * zoom wide, and an offset whose offset / zoom lies in
// [0x3D, size / zoom - 0x3D] is in no strip. One there at the sender stays there at the
// receiver, so a click between the strips does not scroll a narrower view; one in a strip
// keeps its distance to that edge (the same strip). Both machines draw the current player's
// zoom (GameScreen::followView), so the frame's zoom stands for the sender's too.
constexpr int kEdgeStrip = 0x3C;

int32_t floorDiv(int32_t a, int d) { return a >= 0 ? a / d : -((-a + d - 1) / d); }

int32_t edgeOffset(int32_t offset, int32_t senderSize, int size, int zoom) {
    const int z = std::max(zoom, 1);
    const int32_t placed = offset >= senderSize / 2 ? size - (senderSize - offset) : offset;
    const int32_t at = floorDiv(offset, z);
    const bool between = at > kEdgeStrip && at < senderSize / z - kEdgeStrip;
    const int32_t world = size / z;
    if (!between || world < 2 * (kEdgeStrip + 1)) return placed;
    return std::clamp<int32_t>(placed, (kEdgeStrip + 1) * z, (world - kEdgeStrip - 1) * z + z - 1);
}

// Window: a point of a window with controls that hit none at the sender (anchorPoint tries
// them first) hits none here either: moved just outside the control it fell into, to the
// nearest side whose neighbour pixel is in no control (a gap between card buttons scales
// with the canvas, the buttons by their own rule).
void avoidControls(const AnchorFrame& f, int& x, int& y) {
    const auto hit = [&](int px, int py) {
        for (const ScreenRect& c : f.controls)
            if (inside(c, px, py)) return &c;
        return static_cast<const ScreenRect*>(nullptr);
    };
    const ScreenRect* c = hit(x, y);
    if (!c) return;
    const int candidates[4][2] = {{c->x - 1, y}, {c->x + c->w, y}, {x, c->y - 1}, {x, c->y + c->h}};
    int best = -1;
    int64_t bestDistance = 0;
    for (int i = 0; i < 4; ++i) {
        const int cx = candidates[i][0], cy = candidates[i][1];
        if (hit(cx, cy)) continue;
        const int64_t d = std::abs(int64_t(cx) - x) + std::abs(int64_t(cy) - y);
        if (best < 0 || d < bestDistance) {
            best = i;
            bestDistance = d;
        }
    }
    if (best < 0) return; // no free side: left as scaled
    x = candidates[best][0];
    y = candidates[best][1];
}

} // namespace

AnchoredPoint anchorPoint(const AnchorFrame& f, int x, int y) {
    AnchoredPoint p;
    p.base = f.baseWidth;
    p.window = f.window;
    if (f.window == InputWindow::None) {
        if (inside(f.client, x, y) && f.zoom > 0) {
            p.anchor = InputAnchor::Map;
            // floor division: a click left of / above the view stays there
            const auto world = [&](int v, int view, int origin) {
                const int d = v - view;
                return origin + (d >= 0 ? d / f.zoom : -((-d + f.zoom - 1) / f.zoom));
            };
            p.x = world(x, f.view.x, f.originX);
            p.y = world(y, f.view.y, f.originY);
            return p;
        }
        if (x >= f.map.x + f.map.w) {
            p.anchor = InputAnchor::Right;
            p.x = x - f.width;
            p.y = y;
            return p;
        }
        // elsewhere on the canvas: relative to the whole canvas
        p.window = InputWindow::Canvas;
        p.anchor = InputAnchor::Window;
        p.x = x;
        p.y = y;
        p.w = clampSize(f.width);
        p.h = clampSize(f.height);
        return p;
    }
    for (size_t i = 0; i < f.controls.size() && i < kMaxInputControls; ++i) {
        const ScreenRect& c = f.controls[i];
        if (!inside(c, x, y)) continue;
        p.anchor = InputAnchor::Control;
        p.control = int(i);
        p.x = x - c.x;
        p.y = y - c.y;
        p.w = clampSize(c.w);
        p.h = clampSize(c.h);
        return p;
    }
    p.anchor = f.window == InputWindow::Surroundings ? InputAnchor::Edge : InputAnchor::Window;
    p.x = x - f.frame.x;
    p.y = y - f.frame.y;
    p.w = clampSize(f.frame.w);
    p.h = clampSize(f.frame.h);
    return p;
}

void placePoint(const AnchorFrame& f, const AnchoredPoint& p, int& x, int& y) {
    switch (p.anchor) {
    case InputAnchor::Canvas:
        x = p.x;
        y = p.y;
        return;
    case InputAnchor::Map:
        // The sender clicked in its map client (anchorPoint), so the point stays in this
        // map client (the test of WM_LBUTTONDOWN that opens MCTRL there, seg6:1798 ->
        // seg4:0F52, game_window_input.cpp): a world pixel beyond this machine's smaller
        // view goes to its nearest edge. The steering cross is then opened there and
        // steers relative to its own box (seg4:103B, MouseControlView), as the owner's.
        x = f.view.x + (p.x - f.originX) * f.zoom;
        y = f.view.y + (p.y - f.originY) * f.zoom;
        if (f.client.w > 0 && f.client.h > 0) {
            x = std::clamp(x, f.client.x, f.client.x + f.client.w - 1);
            y = std::clamp(y, f.client.y, f.client.y + f.client.h - 1);
        }
        return;
    case InputAnchor::Right:
        x = f.width + scaled(p.x, f.baseWidth, p.base);
        y = scaled(p.y, f.baseWidth, p.base);
        return;
    case InputAnchor::Control:
        if (p.control >= 0 && size_t(p.control) < f.controls.size()) {
            const ScreenRect& c = f.controls[size_t(p.control)];
            x = c.x + scaled(p.x, c.w, p.w);
            y = c.y + scaled(p.y, c.h, p.h);
            return;
        }
        x = f.frame.x + p.x; // the receiver lacks that rectangle: unscaled in its window
        y = f.frame.y + p.y;
        return;
    case InputAnchor::Edge:
    case InputAnchor::Window:
        break;
    }
    if (p.window == InputWindow::Canvas) {
        x = scaled(p.x, f.width, p.w);
        y = scaled(p.y, f.height, p.h);
    } else if (f.frame.w <= 0 || f.frame.h <= 0) {
        // The window is not open here (a button-up after its down closed it): as if it were
        // centred on the canvas at the sender's size, as most windows are.
        x = f.width / 2 - p.w / 2 + p.x;
        y = f.height / 2 - p.h / 2 + p.y;
    } else if (p.anchor == InputAnchor::Edge) {
        x = f.frame.x + edgeOffset(p.x, p.w, f.frame.w, f.zoom);
        y = f.frame.y + edgeOffset(p.y, p.h, f.frame.h, f.zoom);
    } else {
        x = f.frame.x + scaled(p.x, f.frame.w, p.w);
        y = f.frame.y + scaled(p.y, f.frame.h, p.h);
        avoidControls(f, x, y);
    }
}

} // namespace dtvr
