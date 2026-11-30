// SPDX-License-Identifier: GPL-3.0-only
// The palette fades of rally.exe's intro (seg5:3483 to white, seg5:3623 back), one
// channel of entries 1..0xFE after a number of 15 ms steps. No SDL. Evidence in
// docs/formats.md (intro, state 11).
#pragma once

#include <cstdint>

namespace dtvr {

// seg5:3483: a channel below 0xE1 grows by 0x1E and marks the step as changed
// (34E5-34F9); from 0xE1 on it becomes 0xFF without the mark (3501-3507), so the
// loop (359F) ends with the step that lifts the last channels from 0xE1..0xFE.
// `changed`: the last step took the add branch.
inline uint8_t fadeToWhite(uint8_t value, int steps, bool& changed) {
    changed = false;
    for (int s = 0; s < steps; ++s) {
        changed = value < 0xE1;
        value = changed ? uint8_t(value + 0x1E) : uint8_t(0xFF);
    }
    return value;
}

// seg5:3623 from white: a 16-bit work value starts at target + 0xFF (3682-36D2); a
// step, while target + 0x1E < shown (3704-371B), takes 0x1E off it and shows
// min(work, 0xFF) (372A-375E), otherwise it shows the target (376A-377A). So a bright
// channel stays white longer and every channel arrives after about eight steps.
// `changed`: the last step took 0x1E off (seg5:3762, the loop's test at 38B7).
inline uint8_t fadeBackFromWhite(uint8_t target, int steps, bool& changed) {
    int shown = 0xFF, work = target + 0xFF;
    changed = false;
    for (int s = 0; s < steps; ++s) {
        changed = target + 0x1E < shown;
        if (changed) {
            work -= 0x1E;
            shown = work >= 0x100 ? 0xFF : work;
        } else {
            shown = target;
        }
    }
    return uint8_t(shown);
}

} // namespace dtvr
