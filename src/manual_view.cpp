// SPDX-License-Identifier: GPL-3.0-only
#include "manual_view.hpp"
#include "texture_upload.hpp"

#include "data_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

// The recomp menu's colours (src/recomp_menu_view.cpp).
constexpr SDL_Color kGold{214, 170, 80, 255};
constexpr SDL_Color kText{238, 226, 200, 255};
constexpr SDL_Color kMuted{170, 150, 118, 255};
constexpr SDL_Color kDark{34, 22, 12, 255};

void fill(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c, Uint8 alpha) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, alpha);
    SDL_RenderFillRect(r, &rect);
}

void frame(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c, int width) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    for (int i = 0; i < width; ++i) {
        const SDL_Rect f{rect.x + i, rect.y + i, rect.w - 2 * i, rect.h - 2 * i};
        SDL_RenderDrawRect(r, &f);
    }
}

bool inside(const SDL_Rect& r, int x, int y) {
    const SDL_Point p{x, y};
    return SDL_PointInRect(&p, &r) == SDL_TRUE;
}

} // namespace

ManualView::ManualView(SDL_Renderer* renderer, const fs::path& root, const ScreenLayout& layout, TextRenderer& text)
    : renderer_(renderer), root_(root), layout_(layout), text_(text) {}

void ManualView::setSources(char languageLetter, SpriteLookup sprites) {
    if (languageLetter != language_) cards_.clear();
    language_ = languageLetter;
    sprites_ = std::move(sprites);
}

int ManualView::px(double v) const { return int(std::lround(v * layout_.height / 768.0)); }

SDL_Rect ManualView::Geometry::cell(int index) const {
    const int c = index % ManualState::kColumns, r = index / ManualState::kColumns;
    return {left.x + c * (cellW + gap), left.y + r * (cellH + gap), cellW, cellH};
}

SDL_Rect ManualView::Geometry::row(int index) const {
    return {left.x, left.y + index * rowH, left.w, rowH - 2};
}

ManualView::Geometry ManualView::geometry(const SDL_Rect& area) const {
    Geometry g;
    const int tabW = px(110), tabH = px(28);
    for (int i = 0; i < 3; ++i) g.tabs[i] = {area.x + i * (tabW + px(12)), area.y, tabW, tabH};
    const int top = area.y + tabH + px(14), h = area.y + area.h - top - px(8);
    // Cards: 8 columns in card proportion (130 x 187), six rows; the detail panel on the right.
    g.gap = px(6);
    const int gridW = area.w * 52 / 100;
    g.cellW = (gridW - (ManualState::kColumns - 1) * g.gap) / ManualState::kColumns;
    g.cellH = std::min(g.cellW * 187 / 130, (h - 5 * g.gap) / 6);
    g.cellW = std::min(g.cellW, g.cellH * 130 / 187);
    g.left = {area.x, top, gridW, h};
    g.right = {area.x + gridW + px(16), top, area.w - gridW - px(16), h};
    g.rowH = px(34);
    return g;
}

SDL_Texture* ManualView::card(int type) {
    if (cardsArt_ != layout_.artDir) {
        cards_.clear();
        cardsArt_ = layout_.artDir;
    }
    if (auto it = cards_.find(type); it != cards_.end()) return it->second.get();
    Texture texture(nullptr, SDL_DestroyTexture);
    // seg3:0488 "%s\%d\%c\%dcard_%.2d.bmp" (as src/card_view.cpp): art directory, language.
    char name[32];
    std::snprintf(name, sizeof name, "%dcard_%02d.bmp", layout_.artDir, type + 1);
    const fs::path path = findCaseInsensitive(root_, fs::path("bmp") / std::to_string(layout_.artDir) / languageDir(language_) / name);
    if (!path.empty()) {
        try {
            auto surface = loadBmp(path);
            texture.reset(createTexture(renderer_, surface.get()));
        } catch (const std::exception&) {
        }
    }
    SDL_Texture* raw = texture.get();
    cards_.emplace(type, std::move(texture));
    return raw;
}

void ManualView::drawDetail(const SDL_Rect& r, const char* title, const char* subtitle, const char* text,
                            SDL_Texture* picture, double pictureScale) {
    fill(renderer_, r, SDL_Color{0, 0, 0, 255}, 70);
    fill(renderer_, SDL_Rect{r.x, r.y, std::max(3, px(4)), r.h}, kGold, 255);
    const int pad = px(14);
    int x = r.x + pad, y = r.y + pad;
    int textTop = y;
    if (picture) {
        int w = 0, h = 0;
        SDL_QueryTexture(picture, nullptr, nullptr, &w, &h);
        const SDL_Rect dst{x, y, int(w * pictureScale), int(h * pictureScale)};
        SDL_RenderCopy(renderer_, picture, nullptr, &dst);
        frame(renderer_, dst, kDark, 1);
        x = dst.x + dst.w + pad;
        textTop = dst.y + dst.h + pad;
    }
    const int headW = r.x + r.w - pad - x;
    text_.draw(renderer_, title, ScreenRect{x, y, headW, px(26)}, TextStyle{px(22), true, false, false, false, 0, kGold});
    if (subtitle && *subtitle)
        text_.drawWrapped(renderer_, subtitle, ScreenRect{x, y + px(32), headW, px(60)},
                          TextStyle{px(14), true, false, false, false, 0, kMuted});
    if (!picture) textTop = y + px(subtitle && *subtitle ? 70 : 36);
    text_.drawWrapped(renderer_, text, ScreenRect{r.x + pad, textTop, r.w - 2 * pad, r.y + r.h - textTop - pad},
                      TextStyle{px(16), true, false, false, false, 0, kText});
}

void ManualView::draw(const SDL_Rect& area, const ManualState& state, bool focused) {
    const Geometry g = geometry(area);
    const ManualLanguage lang = language();
    const ManualLabels& labels = manualLabels(lang);
    for (int i = 0; i < 3; ++i) {
        const bool on = int(state.tab()) == i;
        fill(renderer_, g.tabs[i], on ? kGold : SDL_Color{78, 64, 52, 255}, on ? (focused ? 255 : 170) : 200);
        text_.draw(renderer_, labels.tabs[size_t(i)], ScreenRect{g.tabs[i].x, g.tabs[i].y + (g.tabs[i].h - px(20)) / 2, g.tabs[i].w, px(20)},
                   TextStyle{px(17), true, false, true, false, 0, on ? kDark : kText});
    }
    if (state.tab() == ManualState::Tab::Cards) {
        for (int t = 0; t < kManualCards; ++t) {
            const SDL_Rect c = g.cell(t);
            if (SDL_Texture* pic = card(t)) SDL_RenderCopy(renderer_, pic, nullptr, &c);
            else fill(renderer_, c, SDL_Color{78, 64, 52, 255}, 255);
            if (t == state.card()) {
                const SDL_Rect f{c.x - 3, c.y - 3, c.w + 6, c.h + 6};
                frame(renderer_, f, focused ? kGold : kMuted, std::max(2, px(3)));
            }
        }
        const ManualCard& mc = manualCard(state.card(), lang);
        char counter[32];
        std::snprintf(counter, sizeof counter, labels.counter, state.card() + 1, kManualCards);
        const std::string subtitle = std::string(mc.group) + "\n" + counter;
        SDL_Texture* pic = card(state.card());
        double scale = 0;
        if (pic) {
            int w = 0, h = 0;
            SDL_QueryTexture(pic, nullptr, nullptr, &w, &h);
            scale = std::min(double(px(150)) / std::max(1, h), double(g.right.w * 4 / 10) / std::max(1, w));
        }
        drawDetail(g.right, mc.name, subtitle.c_str(), mc.text, pic, scale);
        return;
    }
    const std::vector<ManualEntry>& list = state.tab() == ManualState::Tab::Fields ? manualFields(lang) : manualDrago(lang);
    const SDL_Rect listArea{g.left.x, g.left.y, g.left.w * 7 / 10, g.left.h};
    for (size_t i = 0; i < list.size(); ++i) {
        SDL_Rect row = g.row(int(i));
        row.w = listArea.w;
        const bool on = int(i) == state.entry();
        if (on) {
            fill(renderer_, row, SDL_Color{255, 236, 190, 255}, focused ? 40 : 20);
            fill(renderer_, SDL_Rect{row.x, row.y, std::max(3, px(5)), row.h}, focused ? kGold : kMuted, 255);
        } else if (i % 2 == 0) {
            fill(renderer_, row, SDL_Color{0, 0, 0, 255}, 40);
        }
        int textX = row.x + px(14);
        if (*list[i].icon && sprites_) {
            if (SDL_Texture* icon = sprites_(list[i].icon)) {
                int w = 0, h = 0;
                SDL_QueryTexture(icon, nullptr, nullptr, &w, &h);
                const int ih = std::min(h, row.h - 6), iw = w * ih / std::max(1, h);
                const SDL_Rect dst{textX, row.y + (row.h - ih) / 2, iw, ih};
                SDL_RenderCopy(renderer_, icon, nullptr, &dst);
            }
        }
        textX += px(34);
        text_.draw(renderer_, list[i].title, ScreenRect{textX, row.y + (row.h - px(20)) / 2, row.x + row.w - textX, px(20)},
                   TextStyle{px(17), true, false, false, false, 0, on ? kGold : kText});
    }
    const ManualEntry& e = list[size_t(std::clamp(state.entry(), 0, int(list.size()) - 1))];
    const SDL_Rect detail{listArea.x + listArea.w + px(16), g.left.y, area.x + area.w - (listArea.x + listArea.w + px(16)), g.left.h};
    SDL_Texture* icon = (*e.icon && sprites_) ? sprites_(e.icon) : nullptr;
    drawDetail(detail, e.title, "", e.text, icon, 1.0);
}

bool ManualView::click(const SDL_Rect& area, ManualState& state, int x, int y) const {
    const Geometry g = geometry(area);
    for (int i = 0; i < 3; ++i)
        if (inside(g.tabs[i], x, y)) { state.setTab(ManualState::Tab(i)); return true; }
    if (state.tab() == ManualState::Tab::Cards) {
        for (int t = 0; t < kManualCards; ++t)
            if (inside(g.cell(t), x, y)) { state.selectCard(t); return true; }
        return false;
    }
    const int count = int(state.tab() == ManualState::Tab::Fields ? manualFields(language()).size()
                                                                  : manualDrago(language()).size());
    for (int i = 0; i < count; ++i) {
        SDL_Rect row = g.row(i);
        row.w = g.left.w * 7 / 10;
        if (inside(row, x, y)) { state.selectEntry(i, count); return true; }
    }
    return false;
}

} // namespace dtvr
