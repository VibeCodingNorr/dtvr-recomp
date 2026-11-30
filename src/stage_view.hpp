// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement of rally.exe (seg7:372F(mode); round 49): the show
// master on butt/club_map.bmp pulls the lever, a light (ziel\licht.sbs) jumps over
// the destination towns and stops on the new destination; voices of
// butt/<lang>/voice/zielsuch. Evidence and simplifications in docs/formats.md
// "Destination announcement".
#pragma once

#include "window_border.hpp"

#include "announce_light.hpp"
#include "board.hpp"
#include "sdl_assets.hpp"
#include "sound.hpp"
#include "subtitle_view.hpp"

#include <SDL.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dtvr {

class StageView {
public:
    // B1-B8 of assorted.sbs for the 8-pixel border of seg6:1A68 (round 112).
    void setSprites(SpriteLookup sprites) { borderSprites_ = std::move(sprites); }
    StageView(SDL_Renderer* renderer, const std::filesystem::path& root, char language, const int& canvasWidth, const int& canvasHeight,
              const Board& board, const std::vector<Town>& towns);
    // mode 2 game start, 1 new stage, 3 last stage; variant 0-4 of Part01-04. The light's
    // rule (AnnouncementLight): DS:A10B / A10D when the announcement begins, the mask
    // DS:A10F and the players (seg5:1E2C's occupied test); `players` must outlive the scene.
    struct LightRule { int start = -1, reached = -1; uint16_t mask = 0; const std::vector<PlayerSlot>* players = nullptr; };
    bool start(int mode, int variant, int destination, const LightRule& rule, SoundPlayer* sound, Uint32 now);
    bool active() const { return active_; }
    void setSubtitles(SubtitleView* subtitles) { subtitles_ = subtitles; }
    // seg7:3AC8: with subtitles on, seg6:160B(hwnd, 0, -22) lifts the centred window.
    int lift() const { return subtitles_ && subtitles_->enabled() ? 22 : 0; }
    void stop() { active_ = false; }
    // ZIEL (seg7:4D0A / 4D35): Escape, Space, Enter or a left click clear DS:A29C,
    // which ends the current loop only; the voice stops at once (see skip).
    void skip(Uint32 now);
    void update(Uint32 now);
    void draw(Uint32 now);

private:
    SpriteLookup borderSprites_;
    enum class Stage { Intro, Pull, Search, Final };
    void enter(Stage stage, Uint32 now, bool skipPart03 = false);
    void voice(const std::string& name);
    bool voiceDone(Uint32 now, Uint32 minimum) const;
    int passes(Uint32 now) const;

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C)
    const int& canvasWidth_; // the shared layout's size (live widescreen switch)
    const int& canvasHeight_;
    const Board& board_;
    const std::vector<Town>& towns_;
    Texture background_{nullptr, SDL_DestroyTexture};
    std::map<std::string, Texture> frames_;
    SoundPlayer* sound_ = nullptr;
    SubtitleView* subtitles_ = nullptr;
    int mode_ = 1, variant_ = 0, destination_ = -1;
    AnnouncementLight light_;      // the jumping light (seg7:3CFA / 3D35..3E0C)
    const std::vector<PlayerSlot>* players_ = nullptr;
    int lastPass_ = 0;
    std::vector<std::string> queue_; // voices of the final stage
    bool active_ = false;
    bool skipped_ = false; // the voice of this stage was stopped by a key
    Stage stage_ = Stage::Intro;
    Uint32 stageStart_ = 0;
};

} // namespace dtvr
