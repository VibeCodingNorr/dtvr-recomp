// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network game; no SDL): a click or mouse position of the input owner, relative to
// the window it is in, so that another machine with another canvas (resolution, widescreen)
// replays it on the same control of the same window.
//
// rally.exe's windows have their own geometry per resolution (layout.hpp): the map window's
// size, and with it the cells under a click, differ. Most dialogs have one fixed size at every
// resolution, centred on the canvas by seg6:0000 (CreateWindow sizes as immediates: MENU
// 0xC0 wide seg5:5254, ESTATES 0x22E x 0x1A4 seg1:4CB6, the card shop seg3:456B, STAT
// seg1:975B, Risiko seg7:67F7, the offer seg8:7027, Nägel seg3:1D27, the flight seg3:3226,
// 0x100 x 0x114 pushed at seg3:3212 / 3215);
// others take their size from the resolution (SELPLAYER seg2:5343 -> seg6:12FA, the card
// window seg3:0887, the message window seg6:5213, the overview OUTLINE seg1:AAD4). So the
// sender names the window that takes the mouse now (InputWindow, in the order of the game
// window's input: GameWindow::inputWindow) and sends the point
//   Map     as a world pixel (no window, in the map window's client): the receiver's view
//           origin and zoom (the host's, GameScreen::followView) place it, kept in the
//           receiver's map client (a smaller view: its nearest edge);
//   Right   relative to the canvas' right edge (no window, beside the map window: the panel,
//           where a left click does nothing);
//   Control relative to the hit-test rectangle it is in (the card buttons, SELPLAYER's
//           drivers), scaled to the receiver's rectangle of the same index;
//   Edge    relative to the nearer edge of the window per axis, unscaled (Umfeld: the 0x3C
//           strips at the view's edges in client pixels / zoom, seg6:1798; map_scroll.cpp
//           surroundingsClickTarget), a point between the strips kept between them;
//   Window  relative to the window's rectangle, scaled to the receiver's rectangle of that
//           window (1:1 for the fixed-size windows); in a window with controls a point that
//           hit none hits none at the receiver.
// Keys and wheel steps carry no point (Canvas: as they are).
#pragma once

#include "layout.hpp"

#include <cstdint>
#include <vector>

namespace dtvr {

enum class InputAnchor : uint8_t { Canvas, Map, Right, Window, Control, Edge };
constexpr uint8_t kInputAnchors = 6;

// The window that takes the mouse (GameWindow::inputWindow). None: no window, the map and
// the main window; Canvas: a window that takes a click anywhere (film, sight, slot machine,
// PICT, the balloon's flight); Cross: a steering cross MCTRL (the map's or the overview's).
enum class InputWindow : uint8_t {
    None, Canvas, Cross, Message, Menu, Statement, Risiko, Invest, Nails, Flight, SelectPlayer, CardShop,
    Cards, Estates, Overview, Surroundings,
    Options, Save // protocol 28: OPTION (the 4:3 stage it is drawn in) and the save dialog
};
constexpr uint8_t kInputWindows = 18;
constexpr uint8_t kMaxInputControls = 32; // more than any window has (8 cards, 8 drivers)
constexpr int kMaxAnchorSize = 8192;      // a window or control size on the wire

// What a machine's game window looks like for the mapping.
struct AnchorFrame {
    int width = 640, height = 480, baseWidth = 640; // canvas and its original width
    ScreenRect map;           // the map window (layout.map)
    ScreenRect client;        // its client area (WM_LBUTTONDOWN opens MCTRL there, seg6:1798)
    ScreenRect view;          // the drawn world area on the canvas (map client + viewport)
    int originX = 0, originY = 0; // the world pixel at the view's top left
    int zoom = 1;             // canvas pixels per world pixel
    InputWindow window = InputWindow::None;
    ScreenRect frame;         // the window's rectangle (window != None)
    std::vector<ScreenRect> controls; // its hit-test rectangles, in a fixed order
};

struct AnchoredPoint {
    InputAnchor anchor = InputAnchor::Canvas;
    InputWindow window = InputWindow::None;
    int control = 0;      // Control: the index into AnchorFrame::controls
    int32_t x = 0, y = 0;
    int32_t base = 640;   // the sender's original canvas width (Right)
    int32_t w = 0, h = 0; // Window / Edge: the sender's window size; Control: its rectangle's
};

AnchoredPoint anchorPoint(const AnchorFrame& frame, int x, int y);
// The canvas point of `point` on this machine (Canvas: as it is). `frame` describes
// `point.window` as this machine has it; a Control index it lacks falls back to the frame.
void placePoint(const AnchorFrame& frame, const AnchoredPoint& point, int& x, int& y);

} // namespace dtvr
