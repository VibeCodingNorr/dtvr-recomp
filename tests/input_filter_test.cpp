// SPDX-License-Identifier: GPL-3.0-only
// seg1:00D2 / 01D7 and DS:94C4 (src/input_filter.hpp): which messages a computer's turn
// drops, which reach the takeover and which windows switch the filter off.
#include "input_filter.hpp"

#include <cstdio>
#include <initializer_list>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // seg1:00F9-015D: 0x100-0x102, 0x201-0x204 and 0x206 are dropped.
    for (PumpMessage m : {PumpMessage::KeyDown, PumpMessage::KeyUp, PumpMessage::Char, PumpMessage::LeftDown,
                          PumpMessage::LeftUp, PumpMessage::LeftDouble, PumpMessage::RightDown,
                          PumpMessage::RightDouble, PumpMessage::Wheel})
        CHECK(filterDrops(m));
    // WM_SYSKEY*, WM_MOUSEMOVE, WM_RBUTTONUP (0x205), the middle button and the rest pass.
    for (PumpMessage m : {PumpMessage::SysKey, PumpMessage::RightUp, PumpMessage::MiddleButton,
                          PumpMessage::MouseMove, PumpMessage::Other})
        CHECK(!filterDrops(m));

    // seg1:01EB-020D: only Escape's WM_KEYDOWN and WM_RBUTTONDOWN act.
    CHECK(reachesTakeOver(PumpMessage::KeyDown, true));
    CHECK(reachesTakeOver(PumpMessage::RightDown, false));
    CHECK(!reachesTakeOver(PumpMessage::KeyDown, false)); // Return, Space, Backspace ...
    CHECK(!reachesTakeOver(PumpMessage::KeyUp, true));
    CHECK(!reachesTakeOver(PumpMessage::Char, true));
    CHECK(!reachesTakeOver(PumpMessage::RightDouble, false)); // 0x206 is only dropped
    CHECK(!reachesTakeOver(PumpMessage::LeftDown, false));

    // seg2:5C02: a computer while a game runs.
    const FilterWindows map;
    CHECK(gameRunningFlag(map));
    CHECK(filterApplies(map, true));
    CHECK(!filterApplies(map, false)); // a human: nothing dropped

    // DS:94C4 = 0: before the game, after it, and while OUTLINE, OPTION, ZIEL, SIEG or BILANZ exist.
    bool FilterWindows::*const off[] = {&FilterWindows::noGame,       &FilterWindows::gameOver,
                                        &FilterWindows::overview,     &FilterWindows::options,
                                        &FilterWindows::finish,       &FilterWindows::announcement,
                                        &FilterWindows::victory,      &FilterWindows::balance};
    for (bool FilterWindows::*field : off) {
        FilterWindows w;
        w.*field = true;
        CHECK(!gameRunningFlag(w));
        CHECK(!filterApplies(w, true));
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
