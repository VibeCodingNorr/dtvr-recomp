// SPDX-License-Identifier: GPL-3.0-only
// The victory sequence SIEG of rally.exe (seg7:71C4 -> seg7:7250(first, second,
// third); round 46): butt/Sieg.bmp with the banner s_bann_d.bmp, the crowd, band
// and speaker of butt/sbs/sieg and intro, the winner's car, the winner animated
// and the second and third places standing, drawn with rally.exe's dirty rectangles
// (VictoryScene, RecordCanvas); the speaker follows SIEG.WAV through sync.dat.
// Evidence in docs/formats.md "Victory sequence".
#pragma once

#include "window_border.hpp"

#include "finale_scenes.hpp"
#include "victory_follow.hpp"
#include "record_canvas.hpp"
#include "sdl_assets.hpp"
#include "voice_sync.hpp"

#include <SDL.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dtvr {

class VictoryView {
public:
    // B1-B8 of assorted.sbs for the 8-pixel border of seg6:1A68 (round 112).
    void setSprites(SpriteLookup sprites) { borderSprites_ = std::move(sprites); }
    // The DAC entries the scene's pixels show (record_canvas.hpp: the cycle stands still).
    void setDac(const DacColours* dac) { dac_ = dac; }
    VictoryView(SDL_Renderer* renderer, const std::filesystem::path& root, char language, const int& canvasWidth, const int& canvasHeight);
    // `ranking` lists slots best first (seg1:8EE1); false when the pictures are missing.
    // SIEG.WAV starts at `now` (seg7:7BC0, just before the loop). RECOMP: `followHost` for a
    // network client's window (followHost, victory_follow.hpp).
    bool start(const std::vector<int>& ranking, Uint32 now, bool followHost = false);
    bool active() const { return active_; }
    void stop() { active_ = false; }
    // seg7:73C5: with subtitles on, seg6:160B(hwnd, 0, -22) lifts the centred window.
    void setLift(int lift) { lift_ = lift; }
    // seg1:3F46's device path for SIEG.WAV (round voice-position); empty: TimerCount.
    void setVoiceDevice(VoiceDeviceQuery device) { device_ = std::move(device); }
    int lift() const { return lift_; }
    void update(Uint32 now); // 20 ms passes; ends after 5000 (seg7:7D4E sends Enter)
    // seg7:7DEA / 7E16: WM_KEYDOWN with Escape, Space or Enter, or WM_LBUTTONDOWN,
    // once the first pass set DS:9CDE (seg7:7CE9).
    bool closes(const SDL_Event& event, Uint32 now) const;
    void draw(Uint32 now);
    // RECOMP (network game, protocol 19): the show as far as it has come (recorded in every
    // window; the host sends it). A following client makes the host's passes with the host's
    // device answers and none ahead of it; it has no clock of its own and is ended by the host.
    const VictoryProgress& progress() const { return progress_; }
    bool following() const { return following_; }
    // `hostActive` false: the host's window has no victory (yet, or no more: once it had one,
    // this one ends as well).
    void followHost(const VictoryProgress& host, bool hostActive);

private:
    SpriteLookup borderSprites_;
    void runPass();

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C)
    const int& canvasWidth_; // the shared layout's size (live widescreen switch)
    const int& canvasHeight_;
    int lift_ = 0;
    const DacColours* dac_ = nullptr;
    RecordCanvas canvas_{0x1E0, 0x168, VictoryScene::kRecords};
    std::unique_ptr<VictoryScene> scene_;
    std::vector<VoiceSyncRecord> sync_;
    const VoiceSyncRecord* voice_ = nullptr; // SIEG.WAV in sync.dat
    VoiceDeviceQuery device_;
    Uint32 started_ = 0, lastPass_ = 0;
    bool active_ = false;
    bool firstPass_ = false; // DS:9CDE
    VictoryProgress progress_, host_; // RECOMP: this window's record, the host's (following)
    bool following_ = false, hostSeen_ = false;
};

} // namespace dtvr
