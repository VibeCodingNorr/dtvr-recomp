// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game, round mp-net-hotseat3; no SDL): a click or mouse position of the
// input owner, relative to the window it is in, so that another machine with another canvas
// (resolution, widescreen) replays it on the same place of the same window.
//
// rally.exe's windows have their own geometry per resolution (layout.hpp): the map window's
// size, and with it the cells under a click, differ; the dialogs, the menus and the message
// window are centred on the canvas (MenuView / EstatesView / CardShopView ... windowRect,
// MessageView seg6:5213, cardWindowLayout seg3:089B) and their art is scaled with the
// resolution (seg6:12FA). So a point is sent as
//   Map    a world pixel (the map window without a window over it): the receiver's own view
//          origin and zoom place it;
//   Cross  relative to the steering cross MCTRL (seg4:103B), which opens at a click;
//   Centre relative to the canvas centre, scaled by the original canvas widths (the windows
//          over the map, and everything else on the canvas);
//   Right  relative to the canvas' right edge (the player panel beside the map window).
// Wheel steps and keys carry no point (Canvas: as they are).
#pragma once

#include "layout.hpp"

#include <cstdint>

namespace dtvr {

enum class InputAnchor : uint8_t { Canvas, Map, Cross, Centre, Right };
constexpr uint8_t kInputAnchors = 5;

// What a machine's game window looks like for the mapping.
struct AnchorFrame {
    int width = 640, height = 480, baseWidth = 640; // canvas and its original width
    ScreenRect map;           // the map window (layout.map)
    ScreenRect view;          // the drawn world area on the canvas (map client + viewport)
    int originX = 0, originY = 0; // the world pixel at the view's top left
    int zoom = 1;             // canvas pixels per world pixel
    bool crossOpen = false;   // MCTRL open: its box
    ScreenRect cross;
    bool windowOpen = false;  // a window over the map (menu, dialog, message ...)
};

struct AnchoredPoint {
    InputAnchor anchor = InputAnchor::Canvas;
    int32_t x = 0, y = 0;
    int32_t base = 640; // the sender's original canvas width (Centre / Right scale)
};

AnchoredPoint anchorPoint(const AnchorFrame& frame, int x, int y);
// The canvas point of `point` on this machine (Canvas: as it is).
void placePoint(const AnchorFrame& frame, const AnchoredPoint& point, int& x, int& y);

} // namespace dtvr
