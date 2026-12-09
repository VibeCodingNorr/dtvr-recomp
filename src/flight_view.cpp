// SPDX-License-Identifier: GPL-3.0-only
#include "flight_view.hpp"
#include "texture_upload.hpp"

#include <algorithm>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

// CreateWindow seg3:3212 / 3215 pushes the width 0x100 before the height 0x114: a
// client area of 240 x 260 (Thin border), the size of butt/f.bmp.
constexpr int kWidth = 0x100, kHeight = 0x114;
constexpr int kRowTop = 0x32, kRowHeight = 0x18, kRowWidth = 0xF0; // seg3:33C8
constexpr SDL_Color kBrown{67, 27, 0, 255}, kWhite{255, 255, 255, 255};

} // namespace

FlightView::FlightView(SDL_Renderer* renderer, const fs::path& root, const ScreenLayout& layout,
                       const std::map<int, std::string>& texts, TextRenderer& text)
    : renderer_(renderer), root_(root), layout_(layout), texts_(texts), text_(text) {}

std::string FlightView::text(int id) const {
    const auto it = texts_.find(id);
    return it == texts_.end() ? std::string() : it->second;
}

void FlightView::open(bool eastOpen, bool lastStage) {
    if (!paper_) {
        if (const fs::path p = findCaseInsensitive(root_, fs::path("butt") / "f.bmp"); !p.empty()) { // DS:3252
            auto surface = loadBmp(p);
            paper_.reset(createTexture(renderer_, surface.get()));
        }
    }
    eastOpen_ = eastOpen;
    lastStage_ = lastStage;
    focus_ = 0;
    open_ = true;
}

SDL_Rect FlightView::windowRect() const {
    // CreateWindow at (0, 0) in the canvas DS:40, centred at the end of WM_CREATE by
    // seg6:0000 (seg3:364C): half the size difference, C division, not below 0.
    return SDL_Rect{(layout_.width - kWidth) / 2, (layout_.height - kHeight) / 2, kWidth, kHeight};
}

SDL_Rect FlightView::box() const { return borderClient(windowRect(), BorderSize::Thin); }

FlightView::Result FlightView::choose(int row) {
    Result r;
    if (row == 1 && lastStage_) { r.closed = true; return r; } // seg3:33F2: Bodennebel (text 8300)
    focus_ = row; // seg3:3441: only an accepted mouse choice changes DS:A2A2
    r.town = text(5602 + row);
    return r;
}

FlightView::Result FlightView::handle(const SDL_Event& event) {
    Result r;
    if (!open_) return r;
    const SDL_Rect b = box();
    auto rowAt = [&](int x, int y) {
        x -= b.x;
        y -= b.y;
        if (x < 0 || x >= kRowWidth || y < kRowTop) return -1;
        const int row = (y - kRowTop) / kRowHeight;
        return row < rows() ? row : -1;
    };
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        if (const int row = rowAt(event.button.x, event.button.y); row >= 0) return choose(row);
    } else if (event.type == SDL_KEYDOWN) {
        // seg3:346D / 34B9 clamp selection; seg3:3565 handles only Up, Down, Enter.
        switch (event.key.keysym.sym) {
        // seg3:34A8 / 34F6: a change plays Plopp02 on channel 2; the ends stay silent.
        case SDLK_UP: if (focus_ > 0) { --focus_; sound_ = 2; } break;
        case SDLK_DOWN: if (focus_ + 1 < rows()) { ++focus_; sound_ = 2; } break;
        case SDLK_RETURN: case SDLK_KP_ENTER: return choose(focus_);
        default: break;
        }
    }
    return r;
}

void FlightView::draw() {
    if (!open_) return;
    drawWindowBorder(renderer_, borderSprites_, windowRect(), BorderSize::Thin); // seg3:3938
    const SDL_Rect b = box();
    if (paper_) { // seg2:913A at (0, 0) at its own size, once (seg3:3775)
        int pw = 0, ph = 0;
        SDL_QueryTexture(paper_.get(), nullptr, nullptr, &pw, &ph);
        const SDL_Rect src{0, 0, std::min(pw, b.w), std::min(ph, b.h)};
        const SDL_Rect dst{b.x, b.y, src.w, src.h};
        SDL_RenderCopy(renderer_, paper_.get(), &src, &dst);
    }
    // seg3:36F6: Arial 20 weight 600 for the heading, 18 for the towns (seg3:3815), colour
    // 0x45, the focused town 0xFF. DrawText format 0x120 (DT_SINGLELINE | DT_NOCLIP: left,
    // top) in the client rectangle with left / top + 10 (seg3:37BF / 37C4); the rows
    // start 0x28 lower (37F4) and step by 0x18 (38A1).
    const TextStyle head{20, true, false, false, false, 0, kBrown};
    text_.draw(renderer_, text(5601), ScreenRect{b.x + 10, b.y + 10, b.w - 10, b.h - 10}, head);
    for (int i = 0; i < rows(); ++i) {
        const TextStyle row{18, true, false, false, false, 0, i == focus_ ? kWhite : kBrown};
        const int top = 10 + 0x28 + i * kRowHeight;
        text_.draw(renderer_, text(5602 + i), ScreenRect{b.x + 10, b.y + top, b.w - 10, b.h - top}, row);
    }
}

} // namespace dtvr
