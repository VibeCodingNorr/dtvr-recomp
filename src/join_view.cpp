// SPDX-License-Identifier: GPL-3.0-only
#include "join_view.hpp"

namespace dtvr {
namespace {

// The save dialog's measures (CreateWindow seg8:B26B, strips seg8:B746, footer seg8:BBD2).
constexpr int kWidth = 0x22E, kRow = 0x2A, kRows = 5; // header, three fields, footer
constexpr SDL_Color kBrown{67, 27, 0, 255}, kWhite{255, 255, 255, 255}; // 0x45, 0xFF

} // namespace

void JoinView::open(const std::string& address, uint16_t port, const std::string& name, bool english) {
    form_.open(address, port, name);
    english_ = english;
    open_ = true;
    SDL_StartTextInput();
}

void JoinView::close() {
    if (open_) SDL_StopTextInput();
    open_ = false;
}

SDL_Rect JoinView::box() const {
    const int h = kRows * kRow;
    return SDL_Rect{(layout_.width - kWidth) / 2, (layout_.height - h) / 2, kWidth, h};
}

std::string JoinView::text(int id) const {
    const auto it = texts_.find(id);
    return it == texts_.end() ? std::string() : it->second;
}

JoinForm::Result JoinView::handle(const SDL_Event& event, int& sound) {
    sound = -1;
    if (!open_) return JoinForm::Result::None;
    if (event.type == SDL_TEXTINPUT) {
        form_.type(event.text.text);
        return JoinForm::Result::None;
    }
    const SDL_Rect b = box();
    if (event.type == SDL_MOUSEBUTTONDOWN) {
        if (event.button.button == SDL_BUTTON_RIGHT) return JoinForm::Result::Cancel; // seg8:B349
        if (event.button.button != SDL_BUTTON_LEFT) return JoinForm::Result::None;
        const int x = event.button.x - b.x, y = event.button.y - b.y;
        if (x < 0 || x >= b.w || y < 0 || y >= b.h) return JoinForm::Result::None;
        const int row = y / kRow - 1; // under the header
        if (row >= JoinForm::kAddress && row < JoinForm::kFooter) {
            form_.setRow(row);
            return JoinForm::Result::None;
        }
        // The footer as seg8:B974 / B9B4: [0, 150) is Nein, [458, 558) acts with the choice.
        if (row == JoinForm::kFooter && x < 0x96) return JoinForm::Result::Cancel;
        if (row == JoinForm::kFooter && x >= 0x1CA) return form_.button() == JoinForm::kNo ? JoinForm::Result::Cancel
                                                                                           : JoinForm::Result::Connect;
        return JoinForm::Result::None;
    }
    if (event.type != SDL_KEYDOWN) return JoinForm::Result::None;
    using K = JoinForm::Key;
    switch (event.key.keysym.sym) {
    case SDLK_UP: return form_.key(K::Up, sound);
    case SDLK_DOWN: case SDLK_TAB: return form_.key(K::Down, sound);
    case SDLK_LEFT: return form_.key(K::Left, sound);
    case SDLK_RIGHT: return form_.key(K::Right, sound);
    case SDLK_RETURN: case SDLK_KP_ENTER: return form_.key(K::Return, sound);
    case SDLK_ESCAPE: return form_.key(K::Escape, sound);
    case SDLK_BACKSPACE: return form_.key(K::Backspace, sound);
    default: return JoinForm::Result::None;
    }
}

void JoinView::draw() {
    if (!open_) return;
    const SDL_Rect b = box();
    const auto blit = [&](const char* name, int y) {
        if (SDL_Texture* t = sprite_(name)) {
            const SDL_Rect dst{b.x, b.y + y, kWidth, kRow};
            SDL_RenderCopy(renderer_, t, nullptr, &dst);
        }
    };
    // Header as seg8:BA8A: KO_Z, the title in Arial 22 weight 600, white, shadow 1.
    blit("KO_Z", 0);
    text_.draw(renderer_, english_ ? "Join a game" : "Spiel beitreten", ScreenRect{b.x + 10, b.y + 10, kWidth - 20, kRow},
               TextStyle{22, true, false, false, false, 1, kWhite});
    // The fields as the slot strips (seg8:B746): KO_ZI and white for the focused one; the
    // label in Arial 13 weight 400 at x 15, the text in SBINPUT's font from x 160.
    static const char* const kLabels[2][3] = {{"Adresse", "Port", "Dein Name"}, {"Address", "Port", "Your name"}};
    static constexpr int kInput[3] = {0x14, 0x11, 0xF}; // SBINPUT's heights (seg1:1C85)
    for (int r = JoinForm::kAddress; r < JoinForm::kFooter; ++r) {
        const bool focused = r == form_.row();
        const int y = (r + 1) * kRow;
        blit(focused ? "KO_ZI" : "KO_Z", y);
        const SDL_Color colour = focused ? kWhite : kBrown;
        text_.draw(renderer_, kLabels[english_ ? 1 : 0][r], ScreenRect{b.x + 15, b.y + y + 12, 140, kRow},
                   TextStyle{13, false, false, false, false, 0, colour});
        TextStyle input{kInput[layout_.resolution()], true, true, false, false, 0, colour};
        input.serif = true;
        const SDL_Rect clip{b.x + 160, b.y + y, kWidth - 175, kRow};
        SDL_RenderSetClipRect(renderer_, &clip);
        text_.draw(renderer_, form_.field(r) + (focused ? "|" : ""), ScreenRect{b.x + 160, b.y + y + 9, kWidth - 175, kRow},
                   input);
        SDL_RenderSetClipRect(renderer_, nullptr);
    }
    // Footer as seg8:BBD2: KO_Z (KO_ZI while the footer row has the focus, recomp: the pad's
    // way to it), text 116 from x 30, text 114 right-aligned to x 528, the chosen one white.
    const int y = JoinForm::kFooter * kRow + kRow;
    blit(form_.row() == JoinForm::kFooter ? "KO_ZI" : "KO_Z", y);
    const TextStyle no{22, true, false, false, false, 0, form_.button() == JoinForm::kNo ? kWhite : kBrown};
    TextStyle ok{22, true, false, false, false, 0, form_.button() == JoinForm::kOk ? kWhite : kBrown};
    ok.right = true;
    text_.draw(renderer_, text(116), ScreenRect{b.x + 0x1E, b.y + y + 8, 200, kRow}, no);
    text_.draw(renderer_, text(114), ScreenRect{b.x + 0x210 - 200, b.y + y + 8, 200, kRow}, ok);
}

} // namespace dtvr
