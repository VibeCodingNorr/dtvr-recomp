// SPDX-License-Identifier: GPL-3.0-only
// seg1:00D2 / 01D7 and DS:94C4 (input_filter.hpp).
#include "input_filter.hpp"

namespace dtvr {

bool filterDrops(PumpMessage message) {
    switch (message) {
    case PumpMessage::KeyDown: case PumpMessage::KeyUp: case PumpMessage::Char:    // 0x100-0x102
    case PumpMessage::LeftDown: case PumpMessage::LeftUp: case PumpMessage::LeftDouble: // 0x201-0x203
    case PumpMessage::RightDown: case PumpMessage::RightDouble:                     // 0x204, 0x206
    case PumpMessage::Wheel: // recomp: stands in for button clicks
        return true;
    case PumpMessage::SysKey: case PumpMessage::RightUp: case PumpMessage::MiddleButton:
    case PumpMessage::MouseMove: case PumpMessage::Other:
        return false;
    }
    return false;
}

bool reachesTakeOver(PumpMessage message, bool escapeKey) {
    return (message == PumpMessage::KeyDown && escapeKey) || message == PumpMessage::RightDown;
}

bool gameRunningFlag(const FilterWindows& w) {
    return !(w.noGame || w.gameOver || w.overview || w.options || w.finish || w.announcement || w.victory
             || w.balance);
}

bool filterApplies(const FilterWindows& windows, bool computerAsked) {
    return computerAsked && gameRunningFlag(windows);
}

} // namespace dtvr
