// SPDX-License-Identifier: GPL-3.0-only
#include "input_anchor.hpp"

namespace dtvr {
namespace {

bool inside(const ScreenRect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// a * num / den rounded towards minus infinity, so a point and its inverse stay together.
int32_t scaled(int32_t a, int num, int den) {
    if (den <= 0 || num == den) return a;
    const int64_t p = int64_t(a) * num;
    return int32_t(p >= 0 ? p / den : -((-p + den - 1) / den));
}

} // namespace

AnchoredPoint anchorPoint(const AnchorFrame& f, int x, int y) {
    AnchoredPoint p;
    p.base = f.baseWidth;
    if (f.crossOpen) {
        p.anchor = InputAnchor::Cross;
        p.x = x - f.cross.x;
        p.y = y - f.cross.y;
    } else if (!f.windowOpen && inside(f.view, x, y) && f.zoom > 0) {
        p.anchor = InputAnchor::Map;
        p.x = f.originX + (x - f.view.x) / f.zoom;
        p.y = f.originY + (y - f.view.y) / f.zoom;
    } else if (!f.windowOpen && x >= f.map.x + f.map.w) {
        p.anchor = InputAnchor::Right;
        p.x = x - f.width;
        p.y = y;
    } else {
        p.anchor = InputAnchor::Centre;
        p.x = x - f.width / 2;
        p.y = y - f.height / 2;
    }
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
    case InputAnchor::Cross:
        x = f.cross.x + p.x;
        y = f.cross.y + p.y;
        return;
    case InputAnchor::Right:
        x = f.width + scaled(p.x, f.baseWidth, p.base);
        y = scaled(p.y, f.baseWidth, p.base);
        return;
    case InputAnchor::Centre:
        x = f.width / 2 + scaled(p.x, f.baseWidth, p.base);
        y = f.height / 2 + scaled(p.y, f.baseWidth, p.base);
        return;
    }
}

} // namespace dtvr
