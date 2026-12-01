// SPDX-License-Identifier: GPL-3.0-only
// The input filter of rally.exe's message pumps (no SDL; round "input-filter").
//
// Every PeekMessage of rally.exe (the main loop seg1:0055 and the modal pump seg6:03F7 at
// seg6:0421 / 0493) passes the message to seg1:00D2 first. While seg2:5C02(DS:94E2) holds
// (seg1:00E6-00F5), i.e. the player table DS:56 exists, the current player's status byte
// (+0 of its 0x522-byte record) is 2 and DS:94C4 ≠ 0, it returns 0 for WM_KEYDOWN, WM_KEYUP,
// WM_CHAR (0x100-0x102), WM_LBUTTONDOWN / UP / DBLCLK (0x201-0x203), WM_RBUTTONDOWN (0x204)
// and WM_RBUTTONDBLCLK (0x206) (seg1:00F9-015D). Such a message is neither translated
// nor dispatched; seg1:01D7 gets it instead and acts only on WM_KEYDOWN VK_ESCAPE or
// WM_RBUTTONDOWN (seg1:01EB-020D: demo end or takeover). Everything else passes:
// WM_SYSKEYDOWN / UP (Alt+F4 reaches the main window's seg4:0048 -> 0EDF), WM_MOUSEMOVE,
// WM_RBUTTONUP (0x205), the middle button and the posted 0x7EF / 0x7F0 (seg1:0176).
//
// DS:94C4 is 1 while a game runs (seg4:064E / 06D3 / 0EBA) and 0 before it (seg4:05E4 /
// 0669 / 0DC2) and after it (seg4:075B, WM_COMMAND 0x424); these windows clear it in their
// WM_CREATE and set it again in their WM_DESTROY: OUTLINE (seg1:A978 / A998), OPTION
// (seg1:B0AB / B150), ZIEL — finish and announcement — (seg7:4DD7 / 4E1C), SIEG (seg7:805C /
// 810C) and BILANZ (seg8:9A5E / 9AA3). While one of them exists nothing is filtered, and
// Escape or the right button takes no computer over.
#pragma once

namespace dtvr {

// The input of the game window as the Windows 3.1 message rally.exe's pump would see.
enum class PumpMessage {
    KeyDown,     // WM_KEYDOWN 0x100
    KeyUp,       // WM_KEYUP 0x101
    Char,        // WM_CHAR 0x102
    SysKey,      // WM_SYSKEYDOWN / WM_SYSKEYUP 0x104 / 0x105 (a key with Alt held, F10)
    LeftDown,    // WM_LBUTTONDOWN 0x201
    LeftUp,      // WM_LBUTTONUP 0x202
    LeftDouble,  // WM_LBUTTONDBLCLK 0x203
    RightDown,   // WM_RBUTTONDOWN 0x204
    RightUp,     // WM_RBUTTONUP 0x205
    RightDouble, // WM_RBUTTONDBLCLK 0x206
    MiddleButton, // WM_MBUTTON* 0x207-0x209
    MouseMove,   // WM_MOUSEMOVE 0x200
    // Recomp: the wheel, which Windows 3.1 lacks; the windows use it only in place of
    // their arrow or page buttons (clicks), so it counts as a button.
    Wheel,
    Other,       // everything else (window, quit, controller events, recomp keys)
};

// seg1:00F9-015D: true for the messages seg1:00D2 drops while seg2:5C02 holds.
bool filterDrops(PumpMessage message);

// seg1:01EB-020D: a dropped message that seg1:01D7 acts on (Escape's WM_KEYDOWN or
// WM_RBUTTONDOWN); escapeKey says whether a KeyDown carries VK_ESCAPE.
bool reachesTakeOver(PumpMessage message, bool escapeKey);

// The windows of the game window that decide DS:94C4.
struct FilterWindows {
    bool noGame = false;       // title, PLAYER, TEMP, the title's dialogs (seg4:05E4 / 0669 / 0DC2)
    bool gameOver = false;     // after SIEG until the title (WM_COMMAND 0x424 -> seg4:075B)
    bool overview = false;     // OUTLINE (seg1:A978)
    bool options = false;      // OPTION (seg1:B0AB)
    bool finish = false;       // the finish ZIEL (seg7:4DD7)
    bool announcement = false; // the announcement ZIEL (seg7:4DD7)
    bool victory = false;      // SIEG (seg7:805C)
    bool balance = false;      // BILANZ (seg8:9A5E)
};

// DS:94C4 as these windows leave it.
bool gameRunningFlag(const FilterWindows& windows);

// seg2:5C02(DS:94E2) as the filter asks it: the asked player is a computer (status byte 2,
// also a Steuerlos drive) while DS:94C4 ≠ 0.
bool filterApplies(const FilterWindows& windows, bool computerAsked);

} // namespace dtvr
