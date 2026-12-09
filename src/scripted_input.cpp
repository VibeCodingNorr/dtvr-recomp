// SPDX-License-Identifier: GPL-3.0-only
#include "scripted_input.hpp"

#include <sstream>
#include <stdexcept>
#include <utility>

namespace dtvr {

namespace {

// A physical button (PadMap names); Up / Down / Left / Right are the d-pad.
bool padState(const std::string& name, PadRaw& state) {
    static const std::pair<const char*, PadPhysical> kDirections[] = {
        {"Up", PadPhysical::DPadUp}, {"Down", PadPhysical::DPadDown},
        {"Left", PadPhysical::DPadLeft}, {"Right", PadPhysical::DPadRight}};
    for (const auto& [n, p] : kDirections)
        if (name == n) { state.buttons = padBit(p); return true; }
    PadPhysical p;
    if (!padPhysicalFromName(name, p)) return false;
    state.buttons = padBit(p);
    return true;
}

} // namespace

std::string numberedShotPath(const std::string& path, int n) {
    const size_t slash = path.find_last_of('/');
    const size_t dot = path.find_last_of('.');
    const bool ext = dot != std::string::npos && (slash == std::string::npos || dot > slash);
    const std::string number = "-" + std::to_string(n);
    return ext ? path.substr(0, dot) + number + path.substr(dot) : path + number;
}

ScriptedInput::ScriptedInput(const std::string& keys) {
    std::istringstream in(keys);
    std::string name;
    while (std::getline(in, name, ',')) {
        if (name.empty()) continue;
        Entry e;
        if (name.rfind("Pad:", 0) == 0) {
            e.pad = true;
            if (!padState(name.substr(4), e.state)) throw std::invalid_argument("--press: unbekannte Pad-Taste " + name);
        } else if (name.rfind("Click", 0) == 0) { // ClickLeft:x:y / ClickRight:x:y (canvas pixels)
            const bool right = name.rfind("ClickRight:", 0) == 0;
            if (!right && name.rfind("ClickLeft:", 0) != 0) throw std::invalid_argument("--press: unbekannter Klick " + name);
            const std::string at = name.substr(right ? 11 : 10);
            const size_t colon = at.find(':');
            if (colon == std::string::npos) throw std::invalid_argument("--press: Klick ohne x:y " + name);
            e.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
            e.x = std::stoi(at.substr(0, colon));
            e.y = std::stoi(at.substr(colon + 1));
        } else if (name.rfind("Text:", 0) == 0) { // typed text (SDL_TEXTINPUT), e.g. an address
            e.text = name.substr(5);
            if (e.text.empty() || e.text.size() >= SDL_TEXTINPUTEVENT_TEXT_SIZE)
                throw std::invalid_argument("--press: leerer oder zu langer Text " + name);
        } else if (name == "Wait") { // nothing in this interval
            e.phase = Entry::Phase::None;
        } else if (name == "Drive" || name == "DriveStop") { // the game window holds a usable arrow / lets go
            e.phase = Entry::Phase::None;
            e.drive = name == "Drive" ? 1 : 2;
        } else if (name == "Close") { // a desktop close (SDL_QUIT)
            e.phase = Entry::Phase::None;
            e.close = true;
        } else if (name == "Shot") { // a numbered screenshot of this frame (--screenshot name-N)
            e.phase = Entry::Phase::None;
            e.shot = true;
        } else {
            // Hold:<key> only presses (a held arrow drives, seg4:01F2), Release:<key> lets go.
            std::string key = name;
            if (name.rfind("Hold:", 0) == 0) e.phase = Entry::Phase::Down, key = name.substr(5);
            else if (name.rfind("Release:", 0) == 0) e.phase = Entry::Phase::Up, key = name.substr(8);
            e.key = SDL_GetKeyFromName(key.c_str());
            if (e.key == SDLK_UNKNOWN) throw std::invalid_argument("--press: unbekannte Taste " + name);
        }
        entries_.push_back(e);
    }
}

bool ScriptedInput::takeText(SDL_Event& event) {
    if (text_.empty()) return false;
    event = SDL_Event{};
    event.type = SDL_TEXTINPUT;
    SDL_strlcpy(event.text.text, text_.c_str(), sizeof(event.text.text));
    text_.clear();
    return true;
}

bool ScriptedInput::takeShot() {
    if (!shotPending_) return false;
    shotPending_ = false;
    return true;
}

int ScriptedInput::takeDrive() {
    const int d = drive_;
    drive_ = 0;
    return d;
}

bool ScriptedInput::takePad(PadRaw& state) {
    if (!padPending_) return false;
    padPending_ = false;
    state = pad_;
    return true;
}

void ScriptedInput::pump(int frame, int interval) {
    if (done() || interval <= 0 || frame < interval || frame % interval != 0) return;
    const Entry& entry = entries_[next_++];
    if (entry.shot) shotPending_ = true;
    if (entry.drive) drive_ = entry.drive;
    if (entry.pad) {
        pad_ = entry.state;
        padPending_ = true;
        return;
    }
    SDL_Event event{};
    if (!entry.text.empty()) { // handed over directly (pushing SDL_TEXTINPUT is not portable)
        text_ = entry.text;
        return;
    }
    if (entry.button != 0) { // a click: down and up at the same point
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = Uint8(entry.button);
        event.button.state = SDL_PRESSED;
        event.button.clicks = 1;
        event.button.x = entry.x;
        event.button.y = entry.y;
        SDL_PushEvent(&event);
        event.type = SDL_MOUSEBUTTONUP;
        event.button.state = SDL_RELEASED;
        SDL_PushEvent(&event);
        return;
    }
    if (entry.close) {
        event.type = SDL_QUIT;
        SDL_PushEvent(&event);
        return;
    }
    if (entry.phase == Entry::Phase::None) return;
    event.key.keysym.sym = entry.key;
    event.key.keysym.scancode = SDL_GetScancodeFromKey(event.key.keysym.sym);
    if (entry.phase != Entry::Phase::Up) {
        event.type = SDL_KEYDOWN;
        event.key.state = SDL_PRESSED;
        SDL_PushEvent(&event);
    }
    if (entry.phase != Entry::Phase::Down) {
        event.type = SDL_KEYUP;
        event.key.state = SDL_RELEASED;
        SDL_PushEvent(&event);
    }
}

} // namespace dtvr
