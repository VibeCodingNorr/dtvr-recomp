// SPDX-License-Identifier: GPL-3.0-only
// Scripted key presses for smoke tests (--press, developer option): the dummy video
// driver has no keyboard, so interactive flows are verified by posting SDL key events.
#pragma once

#include "pad_input.hpp"

#include <SDL.h>

#include <string>
#include <vector>

namespace dtvr {

// "dir/name.bmp", 3 -> "dir/name-3.bmp" (the "Shot" screenshots).
std::string numberedShotPath(const std::string& path, int n);

class ScriptedInput {
public:
    // Comma-separated SDL key names ("Escape,Down,Return"); "Pad:<button>" presses a
    // physical game controller button through the pad mapping and layer (A, B, X, Y,
    // Back, Start, LB, RB, LT, RT, LeftStick, RightStick, Up, Down, Left, Right = d-pad); "ClickLeft:x:y" / "ClickRight:x:y" click at canvas pixels;
    // "Hold:<key>" only presses a key, "Release:<key>" only lets it go, "Wait" skips an interval;
    // "Text:<chars>" types text (SDL_TEXTINPUT; no comma in it); "Shot" asks for a numbered
    // screenshot of this frame (takeShot()); "Drive" holds an arrow the current vehicle can
    // drive (not back), "DriveStop" lets it go (takeDrive()); "Close" posts SDL_QUIT (a
    // desktop close: the quit question of this machine).
    // Throws on an unknown name.
    explicit ScriptedInput(const std::string& keys = {});
    // Posts the next key (down and up) every `interval` frames, the first at `interval`;
    // a pad entry waits in takePad() for the game window's pad tick.
    void pump(int frame, int interval = 10);
    bool done() const { return next_ >= entries_.size(); }
    // The scripted pad press of this frame, if any (taken once).
    bool takePad(PadRaw& state);
    // The scripted text of this frame as an SDL_TEXTINPUT event, if any (taken once).
    bool takeText(SDL_Event& event);
    // Whether a "Shot" entry came due (taken once).
    bool takeShot();
    // 1 for a due "Drive", 2 for "DriveStop", else 0 (taken once).
    int takeDrive();

private:
    struct Entry {
        enum class Phase { Press, Down, Up, None } phase = Phase::Press; // key down and up / Hold / Release / Wait
        SDL_Keycode key = SDLK_UNKNOWN;
        bool pad = false;
        PadRaw state;
        int button = 0, x = 0, y = 0; // a mouse click
        std::string text;             // Text:<chars>, one SDL_TEXTINPUT
        bool shot = false;            // Shot
        int drive = 0;                // Drive 1 / DriveStop 2
        bool close = false;           // Close: SDL_QUIT
    };
    std::vector<Entry> entries_;
    size_t next_ = 0;
    bool padPending_ = false;
    PadRaw pad_;
    std::string text_;
    bool shotPending_ = false;
    int drive_ = 0;
};

} // namespace dtvr
