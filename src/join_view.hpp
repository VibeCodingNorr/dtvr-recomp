// SPDX-License-Identifier: GPL-3.0-only
// The join dialog (RECOMP ADDITION, src/join_form.hpp) drawn as the save dialog of rally.exe
// (seg8:B157, paint seg8:B6B4 / BA8A; src/save_view.hpp): 558 pixels wide, the frames KO_Z /
// KO_ZI of sbs/ls.sbs, a header with the title in Arial 22 weight 600, white, shadow 1,
// strips 42 pixels high (the focused one KO_ZI with white text; the LAN games as the save
// slots' descriptions, Arial 13, the ones that cannot be joined grayed), the footer with the
// language file's texts 116 (Nein) and 114 (Ok), the chosen one white. The fields' text is
// SBINPUT's Times New Roman italic (seg1:1C85) with the caret.
#pragma once

#include "join_form.hpp"
#include "layout.hpp"
#include "text.hpp"

#include <SDL.h>

#include <functional>
#include <map>
#include <string>

namespace dtvr {

class JoinView {
public:
    using SpriteLookup = std::function<SDL_Texture*(const std::string&)>;
    JoinView(SDL_Renderer* renderer, const ScreenLayout& layout, const std::map<int, std::string>& texts,
             TextRenderer& text, SpriteLookup sprite)
        : renderer_(renderer), layout_(layout), texts_(texts), text_(text), sprite_(std::move(sprite)) {}

    void open(const std::string& address, uint16_t port, const std::string& name, bool english);
    void close();
    bool isOpen() const { return open_; }
    JoinForm& form() { return form_; }
    const JoinForm& form() const { return form_; }

    // Keys, typed text and the mouse (canvas coordinates); `sound` for channel 2, -1 none.
    JoinForm::Result handle(const SDL_Event& event, int& sound);
    void draw();
    SDL_Rect box() const;

private:
    std::string text(int id) const;

    SDL_Renderer* renderer_;
    const ScreenLayout& layout_;
    const std::map<int, std::string>& texts_;
    TextRenderer& text_;
    SpriteLookup sprite_;
    JoinForm form_;
    bool open_ = false;
    bool english_ = false;
};

} // namespace dtvr
