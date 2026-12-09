// SPDX-License-Identifier: GPL-3.0-only
// Scrolling of the map window as rally.exe does it (round 67): the origin DS:956A /
// 9568 in 16-pixel tiles is centred on a point (seg6:3064), kept inside the world
// (seg6:2B19) and moved by a large step when the driving vehicle comes near an edge
// (seg2:29EB -> seg6:30F8). No SDL. Evidence in docs/formats.md "Map scrolling".
#pragma once

namespace dtvr {

struct TilePoint { int x = 0, y = 0; };

// The visible world area DS:94DE / 94E0 in world pixels (map window - 16, halved
// with zoom) and the zoom flag DS:9C70.
struct MapViewSize { int width = 0, height = 0; bool zoomed = false; };

// DS:9C70 + 1 as the view uses it. seg2:0407 sets DS:9C70 from +0x15 of DS:94E2
// (seg2:0420..0431, before the centring at 044E) at every turn start, a sleeper's
// included, so it is the zoom of the player of the last turn start (`turnStarter`,
// -1: none; `playerZoom` holds +0x15 of `players` slots). seg6:2E54(2) of an event place
// raises it to 1 without storing it (seg6:2EBD..2EE5; only mode 3 stores, 2E7C..2E8D),
// and seg6:2E54(1) after it gives back the value before.
int viewZoomFactor(const bool* playerZoom, int players, int turnStarter, bool eventPlace);
// The `turnStarter` of viewZoomFactor: the player the view was last centred for
// (`centredFor`, -1: not yet), else `turnPlayer`. seg2:0407 sets DS:9C70 (0431) and the
// origin (044E, seg2:3216) with no paint between them, so the zoom changes with the origin.
int viewZoomPlayer(int centredFor, int turnPlayer);
// seg6:2B19(1): x in [0, 0xFF - ceil(width / 16)], y in [0, 0x100 - ceil(height / 16)].
TilePoint clampOrigin(TilePoint origin, const MapViewSize& view);
// seg6:3064(px, py): origin = (p + 16 - size / 2) >> 4, then clamped.
TilePoint centredOrigin(int px, int py, const MapViewSize& view);
// seg2:29EB: when the vehicle rectangle (world pixels) leaves the view inflated by -32,
// one step (seg6:30F8) towards it, checked up, down, right, left; true when moved.
bool edgeScroll(TilePoint& origin, int left, int top, int right, int bottom, const MapViewSize& view);

// Umfeld (seg6:3C94): one step is (width / ±3) / 16 tiles, both divisions truncated
// toward zero (seg6:17F4, also for y: the code uses DS:94DE there too).
int surroundingsStep(const MapViewSize& view);
// The Umfeld keys (seg6:1991) and the edge strips: the target origin + (dx, dy) steps,
// after the loop's seg6:2B19(1) clamp. dx, dy in {-1, 0, 1}.
TilePoint surroundingsMove(TilePoint origin, int dx, int dy, const MapViewSize& view);
// WM_LBUTTONDOWN of the map window in Umfeld (seg6:1798): (x, y) are client pixels
// divided by zoom + 1 (seg6:17A1). Strips of 0x3C pixels at the edges of the viewport
// DS:94DA..94E0 (left, top 0; width, height of view), inclusive bounds, corner squares
// excluded; the left/top/right/bottom tests run in that order and each one that
// matches sets the target from the origin (a point on two strips moves both axes).
// Returns the clamped new origin; outside every strip the origin is unchanged.
TilePoint surroundingsClick(TilePoint origin, int x, int y, const MapViewSize& view);
// The same before the clamp: the target DS:96A2 / 96A4 the key or click wrote. The loop
// seg6:3CF0 compares it, not the clamped origin, with the origin: a target that differs
// hides, moves, clamps and shows the edge arrows and restarts their count (seg6:3D06 /
// 3D1C / 3D2A / 3D40 / 3D80), even when the clamp gives the same origin back.
TilePoint surroundingsMoveTarget(TilePoint origin, int dx, int dy, const MapViewSize& view);
TilePoint surroundingsClickTarget(TilePoint origin, int x, int y, const MapViewSize& view);

// Umfeld's edge arrows, seg6:3A14(1): the route arrows' four slots DS:A074 + 13k (k = 0 up,
// 1 right, 2 down, 3 left) are set when the origin moved one tile that way passes
// seg6:2B19(0) (no clamp; seg6:3A50-3AE4), at world-pixel positions (seg6:3AE8-3B81;
// viewport left / top DS:94DA / 94DC are 0): up ((w / 2) + (x + 1) * 16, y * 16 + 0x16),
// right (x * 16 + w - 12, h / 2 + (y + 1) * 16), down ((w / 2) + (x + 1) * 16,
// y * 16 + h - 12), left (x * 16 + 0x16, h / 2 + (y + 1) * 16), with the origin (x, y)
// in tiles and w, h = DS:94DE / 94E0. Like every sprite list entry they are drawn at
// (-16, -16) minus the origin (seg2:3EB0).
struct SurroundingsArrows {
    bool shown[4] = {false, false, false, false};
    int x[4] = {0, 0, 0, 0}, y[4] = {0, 0, 0, 0};
};
SurroundingsArrows surroundingsArrows(TilePoint origin, const MapViewSize& view);
// The loop seg6:3CE7 counts its passes from the last show (start, every move: seg6:3D06 /
// 3D40, counter 0 at 3D80): at 12 it hides them (3D94), at 20 shows them again and
// restarts (3DA6). A pass is seg6:0CDF(10) plus the idle pass seg2:1C37, which ends with
// seg6:0CDF(20) (each waits until that many ms of TimerCount have passed since the
// previous call), i.e. 30 ms while a game runs in the active window.
constexpr int kSurroundingsPassMs = 30;
bool surroundingsArrowsVisible(unsigned msSinceShown);

} // namespace dtvr
