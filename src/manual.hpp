// SPDX-License-Identifier: GPL-3.0-only
// The "Spielanleitung" page of the recomp menu (recomp addition, docs/pause-menu.md):
// our own texts about the cards, the fields and Dr. Drago, written from the rules
// rebuilt in this project (docs/formats.md), in German for the German edition and in
// English for the US English one. Card pictures come from the installation at run
// time (src/manual_view.cpp); nothing here copies text of the game or its manual. No SDL.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace dtvr {

enum class ManualLanguage { German, English };
// The language of the edition's language letter (dat/lan.inf: 'd' German, 'e' English).
ManualLanguage manualLanguage(char languageLetter);

struct ManualCard {
    const char* name;  // the card's name in that language
    const char* group; // kind of card and where it is played
    const char* text;  // what it does
};
// Card types 0..40 in the order of the card table (src/cards.hpp, picture card_NN with
// NN = type + 1).
constexpr int kManualCards = 41;
const ManualCard& manualCard(int type, ManualLanguage language);

struct ManualEntry {
    const char* title;
    const char* icon; // a frame of <n>_assort.sbs (the info panel's field marks) or ""
    const char* text;
};
const std::vector<ManualEntry>& manualFields(ManualLanguage language);
const std::vector<ManualEntry>& manualDrago(ManualLanguage language);

struct ManualLabels {
    const char* page;                 // the page's name in the menu
    std::array<const char*, 3> tabs;  // Karten / Felder / Dr. Drago
    const char* hint;                 // footer explanation
    const char* counter;              // "%d / %d" after the card's group
};
const ManualLabels& manualLabels(ManualLanguage language);

// Focus inside the page: the tab and the chosen entry of each tab.
class ManualState {
public:
    static constexpr int kColumns = 8; // cards per row of the grid
    enum class Tab { Cards = 0, Fields = 1, Drago = 2 };
    Tab tab() const { return tab_; }
    int card() const { return card_; }
    int entry() const { return tab_ == Tab::Fields ? field_ : drago_; }
    void setTab(Tab tab) { tab_ = tab; }
    void nextTab(int delta); // wraps over the three tabs
    void selectCard(int type);
    void selectEntry(int row, int count);
    // Arrow keys: the grid moves in both directions (no wrap), a list only up / down.
    // Returns false where nothing moves (Left in column 0 or in a list leaves the page).
    bool move(int dx, int dy, int entries);

private:
    Tab tab_ = Tab::Cards;
    int card_ = 0, field_ = 0, drago_ = 0;
};

} // namespace dtvr
