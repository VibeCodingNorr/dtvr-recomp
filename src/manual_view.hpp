// SPDX-License-Identifier: GPL-3.0-only
// Drawing and mouse of the Spielanleitung page in the recomp menu (src/manual.hpp):
// tabs Karten / Felder / Dr. Drago; the card grid shows the original card pictures of
// the installation (bmp/<n>/<language>/<n>card_NN.bmp, as the card window loads them)
// and the field list the info panel's field marks (<n>_assort.sbs).
#pragma once

#include "layout.hpp"
#include "manual.hpp"
#include "sdl_assets.hpp"
#include "text.hpp"

#include <SDL.h>

#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace dtvr {

class ManualView {
public:
    using SpriteLookup = std::function<SDL_Texture*(const std::string&)>;
    ManualView(SDL_Renderer* renderer, const std::filesystem::path& root, const ScreenLayout& layout, TextRenderer& text);
    void setSources(char languageLetter, SpriteLookup sprites);
    ManualLanguage language() const { return manualLanguage(language_); }
    // `area`: the content below the page title; `focused`: the page has the input.
    void draw(const SDL_Rect& area, const ManualState& state, bool focused);
    // A left click: a tab, a card or a list row; true when it hit one.
    bool click(const SDL_Rect& area, ManualState& state, int x, int y) const;

private:
    struct Geometry {
        SDL_Rect tabs[3];
        SDL_Rect left, right; // the grid / list and the detail panel
        SDL_Rect cell(int index) const;
        int cellW = 0, cellH = 0, gap = 0;
        SDL_Rect row(int index) const;
        int rowH = 0;
    };
    Geometry geometry(const SDL_Rect& area) const;
    int px(double v) const;
    SDL_Texture* card(int type);
    void drawDetail(const SDL_Rect& r, const char* title, const char* subtitle, const char* text, SDL_Texture* picture,
                    double pictureScale);

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    const ScreenLayout& layout_;
    TextRenderer& text_;
    char language_ = 'd';
    SpriteLookup sprites_;
    std::map<int, Texture> cards_; // per type; cleared when the art directory changes
    int cardsArt_ = -1;
};

} // namespace dtvr
