// SPDX-License-Identifier: GPL-3.0-only
// The save dialog of rally.exe (seg8:B157, procedure seg8:B301, paint seg8:B6B4 /
// BA8A; round 33): 558 x 462 pixels, header, nine slot strips and a footer with
// Nein / Ok, all frames of sbs/ls.sbs. Evidence in docs/formats.md "Save dialog".
#pragma once

#include "layout.hpp"
#include "save_slots.hpp"
#include "text.hpp"

#include <SDL.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dtvr {

class SaveView {
public:
    using SpriteLookup = std::function<SDL_Texture*(const std::string&)>;
    SaveView(SDL_Renderer* renderer, const ScreenLayout& layout, const std::map<int, std::string>& texts,
             TextRenderer& text, SpriteLookup sprite);

    // seg8:B24E / B253: each opening selects slot 0 and the Ok footer button.
    void open(bool saving) { open_ = true; saving_ = saving; slot_ = 0; button_ = kOk; shown_.reset(); }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    int slot() const { return slot_; }
    bool saving() const { return saving_; }

    // A slot's label as the dialog draws it: the description, "leer" for an unused slot,
    // another edition's with its mark (drawn grayed unless chosen).
    struct Label {
        std::string text;
        bool foreign = false;
    };
    std::vector<Label> labels(const SaveSlots& slots) const;
    // RECOMP (protocol 28, owner_windows.hpp): the host's save dialog shown on another machine
    // draws the host's labels (`foreign`: one bit per slot) instead of this machine's slots;
    // until they come (with the same input) its slots are blank.
    void showLabels(const std::vector<std::string>& texts, unsigned foreign);
    void awaitLabels() { shown_ = std::vector<Label>(kSaveSlots); }

    enum class Result { None, Close, Confirm };
    Result handle(const SDL_Event& event);
    void draw(const SaveSlots& slots);
    SDL_Rect box() const;

private:
    static constexpr int kOk = 6, kNo = 7; // DS:8D64

    SDL_Renderer* renderer_;
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    const std::map<int, std::string>& texts_;
    TextRenderer& text_;
    SpriteLookup sprite_;
    bool open_ = false;
    bool saving_ = true; // DS:A052: save (text 800) or load (801)
    int slot_ = 0;       // DS:A7B8, reset on every opening
    int button_ = kOk;   // DS:8D64: highlighted footer button
    std::optional<std::vector<Label>> shown_; // another machine's labels (protocol 28)
};

} // namespace dtvr
