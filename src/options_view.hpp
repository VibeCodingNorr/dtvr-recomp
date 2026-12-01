// SPDX-License-Identifier: GPL-3.0-only
// The options window OPTION of rally.exe (seg1:ACE7; round 39): butt/<n>/<lang>/
// menu.bmp, eight switches op_menu/<value><name>.bmp at the places of the player
// setup's drivers (switch i at slot i, table DS:1BD4) and the star of pl_menu (no stop
// window, seg1:AEE3 ff.).
#pragma once

#include "layout.hpp"
#include "sb_button.hpp"
#include "dac_texture.hpp"
#include "sdl_assets.hpp"
#include "settings.hpp"
#include "text.hpp"

#include <SDL.h>

#include <filesystem>
#include <map>
#include <string>

namespace dtvr {

class OptionsView {
public:
    // The DAC writes of the game (water cycle, season land) the pictures follow.
    void setDac(const DacColours* dac) { dac_ = dac; }
    OptionsView(SDL_Renderer* renderer, const std::filesystem::path& root, char language, const ScreenLayout& layout,
                TextRenderer& text);
    // seg1:ADEE copies the values to DS:9478, but nothing reads the copy back.
    void open(const Settings& settings);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    const Settings& settings() const { return settings_; }
    // F12 changes the text smoothing everywhere (game window) and updates the copy.
    void setTextSmoothing(int mode) { settings_.textSmoothing = mode; }

    // Toggled: a switch changed (seg1:B2E2 ff. apply it at once); Close: star, F10 and
    // the cancel of an SBBUTTON run seg1:B539, which keeps the values.
    // RecompMenu: the recomp addition left of the star (not in rally.exe) was
    // clicked or F9 (a key OPTION does not use, seg1:B629; the pad's Y) was pressed:
    // further settings (graphics, sound sets, music volume) in the recomp menu.
    enum class Result { None, Toggled, Close, RecompMenu };
    Result handle(const SDL_Event& event);
    // The SBBUTTON sound of the last handled event for channel 2, -1 none.
    int takeSound() { const int s = sound_; sound_ = -1; return s; }
    int toggled() const { return toggled_; } // the switch of the last Toggled (Settings::Index)
    void draw();

private:
    SDL_Texture* bitmap(const std::filesystem::path& relative);
    SDL_Rect extraRect() const; // the recomp label between the setup's stop place and the star

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C)
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    TextRenderer& text_;
    SetupGeometry geometry_;
    std::map<std::string, DacTexture> cache_; // menu.bmp and the farb switches hold water 0x90..0x99
    const DacColours* dac_ = nullptr;
    Settings settings_;
    bool open_ = false;
    SbButtonGroup buttons_; // ids: switch index, kStar
    int sound_ = -1;
    int toggled_ = -1;
};

} // namespace dtvr
