// SPDX-License-Identifier: GPL-3.0-only
#include "invest_view.hpp"
#include "texture_upload.hpp"

#include "panel.hpp"

#include <algorithm>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

constexpr int kWidth = 0x1BE, kHeight = 0x8A; // CreateWindow seg8:7027
constexpr SDL_Rect kYes{0x82, 0x5A, 0xA0 - 0x82, 0x6E - 0x5A}, kNo{0x154, 0x5A, 0x186 - 0x154, 0x6E - 0x5A}; // seg8:70BB / 70FF
constexpr SDL_Rect kAmount{0xF0, 0x32, 0x15E - 0xF0, 0x46 - 0x32}; // seg8:7AB1
constexpr SDL_Color kBrown{67, 27, 0, 255}, kWhite{255, 255, 255, 255}; // palette 0x45 / 0xFF

} // namespace

InvestView::InvestView(SDL_Renderer* renderer, const fs::path& root, const ScreenLayout& layout,
                       const std::map<int, std::string>& texts, TextRenderer& text)
    : renderer_(renderer), root_(root), layout_(layout), texts_(texts), text_(text) {}

std::string InvestView::text(int id) const {
    const auto it = texts_.find(id);
    return it == texts_.end() ? std::string() : it->second;
}

SDL_Texture* InvestView::bitmap(const std::string& file) {
    auto it = cache_.find(file);
    if (it == cache_.end()) {
        Texture t(nullptr, SDL_DestroyTexture);
        if (const fs::path p = findCaseInsensitive(root_, fs::path("butt") / file); !p.empty()) {
            auto surface = loadBmp(p);
            t.reset(createTexture(renderer_, surface.get()));
        }
        it = cache_.emplace(file, std::move(t)).first;
    }
    return it->second.get();
}

void InvestView::open(bool professor, const std::string& offer, double cash, Uint32 now) {
    professor_ = professor;
    openedAt_ = now;
    offer_ = offer;
    state_.reset(cash); // seg8:75E2-75F9: Ja, not asking, amount 10,000 (DS:8776)
    open_ = true;
}

SDL_Rect InvestView::windowRect() const {
    // CreateWindow at (0, 0) in the canvas window DS:40 (seg8:7027), centred at the end
    // of WM_CREATE by seg6:0000 (seg8:75FD).
    return SDL_Rect{(layout_.width - kWidth) / 2, (layout_.height - kHeight) / 2, kWidth, kHeight};
}

SDL_Rect InvestView::box() const { return borderClient(windowRect(), BorderSize::Thin); }

InvestView::Result InvestView::handle(const SDL_Event& event) {
    Result r;
    if (!open_) return r;
    const SDL_Rect b = box();
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        // WM_LBUTTONDOWN (seg8:70AF): Ja / Nein set DS:8D5A and post Return (70E6 / 712A).
        const SDL_Point at{event.button.x - b.x, event.button.y - b.y};
        if (SDL_PointInRect(&at, &kYes)) { state_.choice = 0; return state_.confirm(); }
        if (SDL_PointInRect(&at, &kNo)) { state_.choice = 1; return state_.confirm(); }
        return r;
    }
    if (event.type != SDL_KEYDOWN) return r;
    using Key = InvestOffer::Key;
    switch (event.key.keysym.sym) { // seg8:73AB
    case SDLK_LEFT: return state_.key(Key::Left);
    case SDLK_RIGHT: return state_.key(Key::Right);
    case SDLK_UP: return state_.key(Key::Up);
    case SDLK_DOWN: return state_.key(Key::Down);
    case SDLK_RETURN: case SDLK_KP_ENTER: return state_.key(Key::Return);
    case SDLK_BACKSPACE: return state_.key(Key::Back);
    case SDLK_ESCAPE: return state_.key(Key::Escape);
    default: return r;
    }
}

void InvestView::draw() {
    if (!open_) return;
    drawWindowBorder(renderer_, borderSprites_, windowRect(), BorderSize::Thin); // seg8:7C63
    const SDL_Rect b = box();
    auto blit = [&](SDL_Texture* t, int x, int y) { // seg2:913A: the bitmap at its own size
        if (!t) return;
        int w = 0, h = 0;
        SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
        SDL_Rect dst{b.x + x, b.y + y, std::min(w, b.w - x), std::min(h, b.h - y)};
        const SDL_Rect src{0, 0, dst.w, dst.h};
        SDL_RenderCopy(renderer_, t, &src, &dst);
    };
    blit(bitmap("unipaper.bmp"), 0, 0);                              // DS:71CD at (0, 0), seg8:771F
    blit(bitmap(professor_ ? "prof.bmp" : "fuss.bmp"), 10, 10);      // DS:71DD / 71E9 at (10, 10), 77CF
    // The text: the client rectangle with left + 0x70, inflated by -10 (seg8:7849 / 7854):
    // DrawText seg2:314A, format 0x110 (DT_WORDBREAK | DT_NOCLIP), colour 0x45.
    const ScreenRect text{b.x + 0x70 + 10, b.y + 10, b.w - 0x70 - 20, b.h - 20};
    const TextStyle body{16, true, false, false, false, 0, kBrown};  // seg6:04F9(0x10, 0, 600, 0)
    TextStyle large{20, true, false, false, false, 0, kBrown};       // seg6:04F9(0x14, 0, 600, 0)
    if (!state_.asking) {
        text_.drawWrapped(renderer_, offer_, text, body);            // DS:8D58 with the name (seg8:77FF)
    } else {
        text_.drawWrapped(renderer_, this->text(5390), text, body);  // 0x150E (seg8:798F)
        // 0x150F one line lower (top + 0x28, seg8:7A52), the amount (seg6:137F) at 7AB1.
        text_.drawWrapped(renderer_, this->text(5391), ScreenRect{text.x, b.y + 0x28 + 10, text.w, b.h - 0x28 - 20}, large);
        text_.draw(renderer_, formatMoney(state_.amount), ScreenRect{b.x + kAmount.x, b.y + kAmount.y, kAmount.w, kAmount.h},
                   large);                                           // colour 0x45 (DS:8D5A is never 2)
    }
    // Ja / Nein in both states (seg8:78D5 / 7938, 7B1D / 7B80): 0xFF for the chosen one.
    large.color = state_.choice == 0 ? kWhite : kBrown;
    text_.draw(renderer_, this->text(115), ScreenRect{b.x + kYes.x, b.y + kYes.y, kYes.w, kYes.h}, large);
    large.color = state_.choice == 1 ? kWhite : kBrown;
    text_.draw(renderer_, this->text(116), ScreenRect{b.x + kNo.x, b.y + kNo.y, kNo.w, kNo.h}, large);
}

} // namespace dtvr
