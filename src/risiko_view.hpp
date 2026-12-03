// SPDX-License-Identifier: GPL-3.0-only
// The Risiko window of rally.exe (seg7:674D, procedure seg7:6BF0; round 58): a
// 0xF6 x 0x9E child window showing a 230 x 142 frame of sbs/risiko.sbs chosen by
// the light DS:9C92 (r-light0/2/3/4, otherwise r-normal); the pressed CHANCE /
// STOP buttons are copied from r-button. Evidence in docs/formats.md "Risiko".
#pragma once

#include "window_border.hpp"

#include "layout.hpp"
#include "sdl_assets.hpp"

#include <SDL.h>

#include <filesystem>
#include <map>
#include <string>

namespace dtvr {

class RisikoView {
public:
    void setSprites(SpriteLookup sprites) { borderSprites_ = std::move(sprites); } // B1-B8
    RisikoView(SDL_Renderer* renderer, const std::filesystem::path& root, const ScreenLayout& layout);
    // The button area at a screen point (seg7:6C83): 1 CHANCE (press), 2 STOP, 0 none.
    int buttonAt(int x, int y) const;
    // WM_KEYDOWN seg7:6C0D / 6C3A: 0x0D, 0x20, 0x43 (C) set DS:A29E (CHANCE, 1); 0x1B,
    // 0x08, 0x53 (S) set DS:A0EE (STOP, 2); other keys nothing (0).
    static int keyButton(SDL_Keycode key) {
        switch (key) {
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_c: return 1;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_s: return 2;
        default: return 0;
        }
    }
    // A button pressed (DS:A29E / DS:A0EE) with the light it met; the flags stay set
    // until the next level (seg7:6874) or the window's end, so a STOP stays pressed
    // (seg7:69B9 repaints it) while its result text is shown.
    void press(int button, int light) { pressed_ = button; heldLight_ = light; }
    // seg7:6A79: after a CHANCE press the window toggles six times every 400 ms
    // (seg6:0CDF(400)) between the normal frame and the light it met, the button
    // pressed (DS:A29E stays set until the next level, seg7:6874).
    static constexpr Uint32 kBlinkStepMs = 400, kBlinkMs = 6 * kBlinkStepMs;
    void blink(int light, Uint32 now) {
        blinkStart_ = now; blinkLight_ = heldLight_ = light; pressed_ = 1;
    }
    bool blinking(Uint32 now) const { return blinkStart_ != 0 && now - blinkStart_ < kBlinkMs; }
    // While the game runs a level the window shows its last repaint (Game::RisikoState
    // shownLight / shownButton); the blink draws CHANCE pressed over its own steps.
    // kUnpaintedLight (RisikoState::kUnpainted): the creation paint, index 0 without a frame.
    static constexpr int kUnpaintedLight = -1;
    void draw(int light, int pressed, Uint32 now) { draw(light, now, blinking(now) ? 1 : pressed); }
    // seg7:69D1 / 6AD6 / 6B3D: the result texts 41001-41003 are shown before the window
    // is destroyed (seg7:6A35 / 6B32 / 6BA1): it stays with the light and button pressed.
    void drawResult(Uint32 now) { draw(heldLight_, now, pressed_); }

    // The window's rectangle for the network game's input (input_anchor.hpp).
    SDL_Rect inputFrame() const { return frame(); }
private:
    SpriteLookup borderSprites_;
    SDL_Rect frame() const;
    void draw(int light, Uint32 now, int pressed);
    void load();

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    std::map<std::string, Texture> frames_;
    bool loaded_ = false;
    int pressed_ = 0;
    Uint32 blinkStart_ = 0;
    int blinkLight_ = 0;
    int heldLight_ = 0;
    SDL_Colour blank_{0, 0, 0, 255}; // palette index 0 of the frames' palette
};

} // namespace dtvr
