// SPDX-License-Identifier: GPL-3.0-only
#include "join_view.hpp"

namespace dtvr {
namespace {

// The save dialog's measures (CreateWindow seg8:B26B, strips seg8:B746, footer seg8:BBD2).
constexpr int kWidth = 0x22E, kRow = 0x2A;
constexpr SDL_Color kBrown{67, 27, 0, 255}, kWhite{255, 255, 255, 255}; // 0x45, 0xFF
constexpr SDL_Color kGrayed{123, 95, 27, 255}; // 0x43, as SaveView's save of another edition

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
    const int h = (1 + int(form_.rows().size())) * kRow; // the header and the rows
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
        const std::vector<JoinForm::Row> rows = form_.rows();
        const int row = y / kRow - 1; // under the header
        if (row < 0 || row >= int(rows.size())) return JoinForm::Result::None;
        if (rows[size_t(row)].kind == JoinForm::RowKind::Footer) {
            // The footer as seg8:B974 / B9B4: [0, 150) is Nein, [458, 558) acts with the choice.
            if (x < 0x96) return JoinForm::Result::Cancel;
            if (x >= 0x1CA) return form_.key(JoinForm::Key::Return, sound);
            return JoinForm::Result::None;
        }
        // A game is chosen like a save slot (seg8:BA3B); a second click on it, or a double
        // click (seg8:B335 posts Enter), joins it.
        const bool game = rows[size_t(row)].kind == JoinForm::RowKind::Game;
        const bool again = game && form_.focusRow() == row;
        if (form_.focusRowAt(row) && game && (again || event.button.clicks == 2))
            return form_.key(JoinForm::Key::Return, sound);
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
    static const char* const kLabels[2][3] = {{"Adresse", "Port", "Dein Name"}, {"Address", "Port", "Your name"}};
    static constexpr int kInput[3] = {0x14, 0x11, 0xF}; // SBINPUT's heights (seg1:1C85)
    const std::vector<JoinForm::Row> rows = form_.rows();
    const int focus = form_.focusRow();
    for (size_t i = 0; i < rows.size(); ++i) {
        const JoinForm::Row& row = rows[i];
        const bool focused = int(i) == focus;
        const int y = int(i + 1) * kRow;
        blit(focused ? "KO_ZI" : "KO_Z", y); // the strips as seg8:B746
        const SDL_Color colour = focused ? kWhite : kBrown;
        switch (row.kind) {
        case JoinForm::RowKind::Game: case JoinForm::RowKind::Note: {
            // As a save slot's description: Arial 13 weight 400 at (15, +10); a game that
            // cannot be joined and the note in the grayed colour.
            const bool game = row.kind == JoinForm::RowKind::Game;
            const bool usable = game && form_.games()[size_t(row.index)].selectable;
            const std::string& label = game ? form_.games()[size_t(row.index)].label : form_.note();
            text_.draw(renderer_, label, ScreenRect{b.x + 15, b.y + y + 10, kWidth - 15, 0x29},
                       TextStyle{13, false, false, false, false, 0, focused ? kWhite : usable ? kBrown : kGrayed});
            break;
        }
        case JoinForm::RowKind::Empty: break; // a strip without text (the fixed height)
        case JoinForm::RowKind::Field: {
            text_.draw(renderer_, kLabels[english_ ? 1 : 0][row.index], ScreenRect{b.x + 15, b.y + y + 12, 140, kRow},
                       TextStyle{13, false, false, false, false, 0, colour});
            TextStyle input{kInput[layout_.resolution()], true, true, false, false, 0, colour};
            input.serif = true; // SBINPUT's Times New Roman italic with the caret
            const SDL_Rect clip{b.x + 160, b.y + y, kWidth - 175, kRow};
            SDL_RenderSetClipRect(renderer_, &clip);
            text_.draw(renderer_, form_.field(row.index) + (focused ? "|" : ""),
                       ScreenRect{b.x + 160, b.y + y + 9, kWidth - 175, kRow}, input);
            SDL_RenderSetClipRect(renderer_, nullptr);
            break;
        }
        case JoinForm::RowKind::Footer: {
            // As seg8:BBD2 (KO_ZI while the footer has the focus, recomp: the pad's way to
            // it): text 116 from x 30, text 114 right-aligned to x 528, the chosen one white.
            const TextStyle no{22, true, false, false, false, 0, form_.button() == JoinForm::kNo ? kWhite : kBrown};
            TextStyle ok{22, true, false, false, false, 0, form_.button() == JoinForm::kOk ? kWhite : kBrown};
            ok.right = true;
            text_.draw(renderer_, text(116), ScreenRect{b.x + 0x1E, b.y + y + 8, 200, kRow}, no);
            text_.draw(renderer_, text(114), ScreenRect{b.x + 0x210 - 200, b.y + y + 8, 200, kRow}, ok);
            break;
        }
        }
    }
}

} // namespace dtvr
