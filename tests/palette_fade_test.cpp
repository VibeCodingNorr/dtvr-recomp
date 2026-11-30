// SPDX-License-Identifier: GPL-3.0-only
// The intro's palette fades: seg5:3483 to white and seg5:3623 back.
#include "palette_fade.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    bool changed = false;
    // To white: +0x1E per step, from 0xE1 on 0xFF.
    CHECK(fadeToWhite(0x00, 1, changed) == 0x1E && changed);
    CHECK(fadeToWhite(0xE0, 1, changed) == 0xFE && changed);
    CHECK(fadeToWhite(0xE1, 1, changed) == 0xFF && !changed); // 3501-3507: no mark
    CHECK(fadeToWhite(0xFF, 1, changed) == 0xFF && !changed);
    CHECK(fadeToWhite(0x00, 8, changed) == 0xF0 && changed);
    CHECK(fadeToWhite(0x00, 9, changed) == 0xFF && !changed); // 0xF0 -> 0xFF in the unmarked branch
    CHECK(fadeToWhite(0x00, 10, changed) == 0xFF && !changed);

    // Back: the work value starts at target + 0xFF, the shown value is min(work, 0xFF).
    CHECK(fadeBackFromWhite(0x00, 1, changed) == 0xE1 && changed);   // 0xFF - 0x1E
    CHECK(fadeBackFromWhite(0xC8, 1, changed) == 0xFF && changed);   // work 0x1A9: still white
    CHECK(fadeBackFromWhite(0xC8, 6, changed) == 0xFF && changed);   // work 0x113
    CHECK(fadeBackFromWhite(0xC8, 7, changed) == 0xF5 && changed);   // work 0xF5
    CHECK(fadeBackFromWhite(0xC8, 8, changed) == 0xD7 && changed);   // work 0xD7
    CHECK(fadeBackFromWhite(0xC8, 9, changed) == 0xC8 && !changed);  // 0xC8 + 0x1E >= 0xD7
    CHECK(fadeBackFromWhite(0x00, 8, changed) == 0x0F && changed);   // 0xFF - 8 * 0x1E
    CHECK(fadeBackFromWhite(0x00, 9, changed) == 0x00 && !changed);  // 0x1E >= 0x0F: target
    CHECK(fadeBackFromWhite(0xFF, 1, changed) == 0xFF && !changed);  // nothing to do
    // Every channel ends after the same number of steps (target + 0x1E >= shown).
    for (int t = 0; t < 0xFF; ++t) {
        CHECK(fadeBackFromWhite(uint8_t(t), 9, changed) == t && !changed);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
