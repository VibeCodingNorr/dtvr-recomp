// SPDX-License-Identifier: GPL-3.0-only
#include "input_anchor.hpp"

#include <algorithm>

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
int32_t edgeOffset(int32_t offset, int32_t senderSize, int size) {
    return offset >= senderSize / 2 ? size - (senderSize - offset) : offset;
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
        x = f.view.x + (p.x - f.originX) * f.zoom;
        y = f.view.y + (p.y - f.originY) * f.zoom;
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
        x = f.frame.x + edgeOffset(p.x, p.w, f.frame.w);
        y = f.frame.y + edgeOffset(p.y, p.h, f.frame.h);
    } else {
        x = f.frame.x + scaled(p.x, f.frame.w, p.w);
        y = f.frame.y + scaled(p.y, f.frame.h, p.h);
    }
}

} // namespace dtvr
