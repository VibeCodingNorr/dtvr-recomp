// SPDX-License-Identifier: GPL-3.0-only
#include "manual.hpp"

#include <algorithm>

namespace dtvr {

ManualLanguage manualLanguage(char languageLetter) {
    return (languageLetter == 'e' || languageLetter == 'E') ? ManualLanguage::English : ManualLanguage::German;
}

void ManualState::nextTab(int delta) {
    tab_ = Tab((int(tab_) + 3 + (delta % 3)) % 3);
}

void ManualState::selectCard(int type) {
    if (type >= 0 && type < kManualCards) card_ = type;
}

void ManualState::selectEntry(int row, int count) {
    if (row < 0 || row >= count) return;
    (tab_ == Tab::Fields ? field_ : drago_) = row;
}

bool ManualState::move(int dx, int dy, int entries) {
    if (tab_ == Tab::Cards) {
        const int column = card_ % kColumns;
        if (dx < 0 && column == 0) return false;
        int next = card_ + dx + dy * kColumns;
        if (dx > 0 && (column == kColumns - 1 || next >= kManualCards)) return true; // stays at the row's end
        if (next < 0 || next >= kManualCards) return true;                           // the grid's edge
        card_ = next;
        return true;
    }
    if (dx < 0) return false;
    int& row = tab_ == Tab::Fields ? field_ : drago_;
    if (entries > 0) row = std::clamp(row + dy, 0, entries - 1);
    return true;
}

} // namespace dtvr
