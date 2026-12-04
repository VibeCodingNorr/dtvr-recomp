// SPDX-License-Identifier: GPL-3.0-only
// The destination announcement of rally.exe (seg7:372F(mode); round 49): the show
// master on butt/club_map.bmp pulls the lever, a light (ziel\licht.sbs) jumps over
// the destination towns and stops on the new destination; voices of
// butt/<lang>/voice/zielsuch. Evidence and simplifications in docs/formats.md
// "Destination announcement".
#pragma once

#include "window_border.hpp"

#include "announce_light.hpp"
#include "announce_show.hpp"
#include "board.hpp"
#include "sdl_assets.hpp"
#include "sound.hpp"
#include "subtitle_view.hpp"
#include "voice_sync.hpp"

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
    // `seed`: the light's presentation generator; 0 takes it from `now` (a local window).
    // RECOMP: a network client gets the host window's seed (ShowState::announceSeed), so
    // the light jumps over the same towns on every machine.
    struct LightRule {
        int start = -1, reached = -1;
        uint16_t mask = 0;
        const std::vector<PlayerSlot>* players = nullptr;
        uint32_t seed = 0;
        // RECOMP: a network client's window follows the host's loop (followHost) instead
        // of its own voice device.
        bool followHost = false;
    };
    bool start(int mode, int variant, int destination, const LightRule& rule, SoundPlayer* sound, Uint32 now);
    bool active() const { return active_; }
    uint32_t lightSeed() const { return lightSeed_; } // the seed of the last start
    // RECOMP (network game): this window's loop as far as it has come (the host sends it,
    // ShowState::announceProgress); a following client takes the host's (a start following
    // the host waits at pass 0 until it is there). followHost makes the host's passes at
    // once, so the window shows the pass of the host frame it shows.
    const AnnounceProgress& progress() const { return show_.progress(); }
    void followHost(const AnnounceProgress& host);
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
    class ShowIo; // AnnounceShow::Io on this window's sound, sync.dat and light
    SpriteLookup borderSprites_;
    void voice(const std::string& name);
    // One pass at least every kSceneStepMs (seg6:0CDF(20) at seg7:444E / 4AD5).
    void runPasses(Uint32 now);
    void followPasses(); // RECOMP: a following client's passes up to the host's
    std::string voiceName(AnnounceShow::Voice voice) const;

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
    AnnounceShow show_;            // the loop seg7:3BB5..46E8 / 4730..4B85
    AnnouncementLight light_;      // the jumping light (seg7:3CFA / 3D35..3E0C)
    const std::vector<PlayerSlot>* players_ = nullptr;
    std::vector<VoiceSyncRecord> sync_; // dat/<c>/sync.dat: talk intervals and cue
    // The voice that seg1:3E64 / 4071 / 414C look at: its sync.dat record (nullptr when
    // none or stopped) and the pass in which it started.
    const VoiceSyncRecord* voiceSync_ = nullptr;
    bool voiceOn_ = false; // a voice was started and not stopped (DS:3E44 clear)
    int pass_ = 0, voicePass_ = 0;
    // Record 4 (the light) is set with frame 0 and countdown 0 at every jump (seg7:3D84..3DD5)
    // and settle (seg7:3F4D..3F98, 45E4.., 47AB..) and stepped with the others in every pass
    // (seg2:6DCB loops over all records): the pass of its last setting.
    int lightSetPass_ = 0;
    uint32_t lightSeed_ = 0;
    bool following_ = false; // RECOMP: a client following the host's loop
    Uint32 nextPass_ = 0, started_ = 0;
    bool active_ = false;
};

} // namespace dtvr
