// SPDX-License-Identifier: GPL-3.0-only
// The window SUBTITLE of rally.exe (seg6:64A5 / 6596 / 6554, procedure seg6:661F):
// with [Setup] Subtitle a strip below the intro, ZIEL, Sieg and BILANZ windows shows
// the language text of the voice playing, timed by dat/<lang>/sync.dat.
#pragma once

#include "window_border.hpp"

#include "sdl_assets.hpp"
#include "text.hpp"
#include "voice_sync.hpp"

#include <SDL.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dtvr {

class SubtitleView {
public:
    void setSprites(SpriteLookup sprites) { borderSprites_ = std::move(sprites); } // B1-B8
    SubtitleView(SDL_Renderer* renderer, const std::filesystem::path& root, char language, TextRenderer& text,
                 const std::map<int, std::string>& texts);
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool enabled() const { return enabled_; }
    // A voice starts below the window `owner` (canvas coordinates, GetWindowRect).
    // `device`: seg1:3F46's device path for the voice's channel (round voice-position).
    // `rule`: how the owner's loop polls the text (voice_sync.hpp). RECOMP (network game):
    // the text is tracked with [Setup] Subtitle off too (only drawn when on), so a host
    // without subtitles still has the text a client shows.
    void voice(const std::string& file, const SDL_Rect& owner, Uint32 now, VoiceDeviceQuery device = {},
               SubtitleRule rule = SubtitleRule::Show);
    void close(); // seg6:6554
    void update(Uint32 now);
    void draw();
    // The text id the window shows now (0: empty or closed).
    uint16_t shown() const { return open_ ? (following_ ? followed_ : track_.shown()) : 0; }
    // RECOMP (network game, protocol 20): a client's window shows the host window's text
    // (ShowState::subtitle) instead of polling its own voice device.
    void setFollowing(bool following) { following_ = following; }
    void followHost(uint16_t text) { followed_ = text; }

private:
    SpriteLookup borderSprites_;
    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C)
    TextRenderer& text_;
    const std::map<int, std::string>& texts_;
    std::vector<VoiceSyncRecord> table_;
    Texture paper_{nullptr, SDL_DestroyTexture};
    SubtitleTrack track_;
    VoiceDeviceQuery device_;
    SDL_Rect rect_{0, 0, 0, 0};
    bool enabled_ = false, open_ = false;
    bool following_ = false;
    uint16_t followed_ = 0;
};

} // namespace dtvr
