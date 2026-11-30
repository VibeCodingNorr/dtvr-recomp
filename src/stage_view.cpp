// SPDX-License-Identifier: GPL-3.0-only
#include "stage_view.hpp"

#include "scene.hpp"

#include <cctype>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

constexpr int kWidth = 480, kHeight = 360, kWindowW = 0x1F0, kWindowH = 0x178;
constexpr int kVoiceChannel = 0;
// Safety cap per voice, above the longest ZIELSUCH voice (Master1, 79.3 s).
constexpr Uint32 kVoiceSafetyMs = 120000;
constexpr int kLightX = 0xB0, kLightY = 0x24; // seg7:3DEF / 3E0C: field cell + offset

const SceneRecord kSpeaking{79, 155, 0, 3, {"rd014", "rd012", "rd011", "rd012", "rd014", "rd012", "rd011", "rd012",
                                           "rd011", "rd012", "rd013", "rd012", "rd013", "rd012", "rd014", "rd012"}}; // DS:4800
const SceneRecord kFoot{74, 276, 0, 999, {"red_foot"}}; // DS:4798
const SceneRecord kLever{150, 184, 0, 999, {"HEBEL"}};  // DS:4AE8
const SceneRecord kPull{80, 159, 0, 3, {"HEBEL05", "HEBEL06", "HEBEL07", "HEBEL08", "HEBEL08", "HEBEL08", "HEBEL08",
                                        "HEBEL08", "HEBEL09", "HEBEL10", "HEBEL11", "HEBEL12", "HEBEL13", "HEBEL13",
                                        "HEBEL13", "HEBEL13", "HEBEL13", "HEBEL13", "HEBEL13", "HEBEL13", "HEBEL13",
                                        "HEBEL13", "HEBEL13"}};         // DS:4A30
const SceneRecord kHold{80, 159, 0, 3, {"HEBEL02", "HEBEL03", "HEBEL02", "HEBEL03", "HEBEL04"}}; // DS:4938
const SceneRecord kLight{0, 0, 0, 1, {"licht1", "licht2"}};  // DS:4782 (delay 0: every pass)

} // namespace

StageView::StageView(SDL_Renderer* renderer, const fs::path& root, char language, const int& canvasWidth, const int& canvasHeight,
                     const Board& board, const std::vector<Town>& towns)
    : renderer_(renderer), root_(root), language_(language), canvasWidth_(canvasWidth), canvasHeight_(canvasHeight), board_(board),
      towns_(towns) {}

bool StageView::start(int mode, int variant, int destination, const LightRule& rule, SoundPlayer* sound, Uint32 now) {
    active_ = false;
    skipped_ = false;
    const fs::path butt("butt");
    Surface scene = loadBmp(findCaseInsensitive(root_, butt / "club_map.bmp")); // DS:4D19
    if (!scene || !scene->format->palette) return false;
    background_.reset(SDL_CreateTextureFromSurface(renderer_, scene.get()));
    frames_.clear();
    for (const char* file : {"ziel/hebel.sbs", "intro/red_foot.sbs", "intro/redet.sbs", "ziel/licht.sbs"})
        loadSbsTextures(renderer_, findCaseInsensitive(root_, butt / "sbs" / file), scene->format->palette, frames_, 0xFF);
    mode_ = mode;
    variant_ = variant;
    destination_ = destination;
    sound_ = sound;
    lastPass_ = 0;
    // rally.exe's jumps draw from the game's rand() (seg7:3D75 -> seg5:1E2C); how many
    // there are depends on the voice Part02's playback (state 3 at seg7:3F28) and on a
    // key (seg7:45E4), so the recomp gives them a presentation generator of their own and
    // keeps the game's numbers apart (docs/formats.md "Stage announcement light").
    players_ = rule.players;
    light_.reset(rule.start, rule.reached, rule.mask, now | 1u);
    active_ = background_ != nullptr && destination >= 0;
    if (active_) enter(Stage::Intro, now);
    return active_;
}

void StageView::voice(const std::string& name) {
    if (sound_) sound_->playVoice(kVoiceChannel, findCaseInsensitive(root_, fs::path("butt") / languageDir(language_) / "voice" / "zielsuch" / (name + ".wav")));
    if (subtitles_) // seg6:64A5 below this window (0x1F0 x 0x178, centred by seg6:0000)
        subtitles_->voice(name + ".wav", SDL_Rect{(canvasWidth_ - kWindowW) / 2, (canvasHeight_ - kWindowH) / 2 - lift(), kWindowW, kWindowH},
                          SDL_GetTicks());
}

bool StageView::voiceDone(Uint32 now, Uint32 minimum) const {
    if (skipped_) return true; // seg1:3E64 reports the stopped voice as finished
    if (now - stageStart_ < minimum) return false;
    // rally.exe waits for the voice's end (seg1:3E64) however long it is (Master1 runs
    // 79 s); the cap only keeps a stalled audio device from holding the scene forever.
    if (now - stageStart_ > kVoiceSafetyMs) return true;
    return !sound_ || !sound_->busy(kVoiceChannel);
}

int StageView::passes(Uint32 now) const { return int((now - stageStart_) / kSceneStepMs); }

// The key handler itself (seg7:4D22 / 4D37) only repaints PLINFO (seg5:607B(-1)) and
// clears DS:A29C; the voice stops in the loop: seg1:38B7 (waveOutReset) where the loop
// goes on (seg7:46BC, 4B59), else ZIEL's WM_DESTROY after the clean-up (seg7:4CC2 ->
// 4E28 -> seg1:3C3B). Either way it stops at once.
void StageView::skip(Uint32 now) {
    if (!active_) return;
    if (sound_) sound_->stop(kVoiceChannel);
    if (mode_ == 3) { // loop seg7:4730..4B85
        if (stage_ == Stage::Intro) { skipped_ = true; return; } // seg7:4B38: state 0 goes on without Master1
        active_ = false; // seg7:4B89 searches the destination list (60 slots), no passes; clean-up 4C28
        return;
    }
    // Loop seg7:3BB5..46E8 (seg7:44B1): in the states before 4 and in state 4 (Part03;
    // the test at seg7:44CA is a far pointer to seg1:3E64, never 0) seg7:44D4..46BC puts
    // the light on the destination (DS:A10D = [bp-0x38], seg7:45E7), sets state 4 and
    // stops the voice (seg1:38B7, DS:3E44 = 1) without starting one. The next pass finds
    // state 4 with seg1:3E64 = 0 (seg7:406C) and starts the town's name (state 5,
    // seg7:4078..4176), then Part04: Part03 is skipped. In states 5 / 6 the
    // announcement ends (seg7:46EC).
    if (stage_ != Stage::Final || queue_.size() == 2) {
        enter(Stage::Final, now, true);
        return;
    }
    active_ = false;
}

void StageView::enter(Stage stage, Uint32 now, bool skipPart03) {
    skipped_ = false;
    stage_ = stage;
    stageStart_ = now;
    lastPass_ = 0;
    const std::string v(1, char('a' + variant_));
    switch (stage) {
    case Stage::Intro: voice(mode_ == 3 ? "master1" : "part01" + v); break; // DS:4D3A / 4DF0
    case Stage::Pull: break;
    case Stage::Search: if (mode_ != 3) voice("part02" + v); break;       // DS:4D6E
    case Stage::Final: {
        light_.settle(destination_); // seg7:3F43 / 45E7: DS:A10D = the destination chosen first
        int town = -1;
        const Field& f = board_.fields[size_t(destination_)];
        for (size_t t = 0; t < towns_.size(); ++t)
            if (towns_[t].x == f.x && towns_[t].y == f.y) town = int(t);
        std::string name = town >= 0 ? finishPhotoName(towns_[size_t(town)].name) : "";
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (mode_ == 3) queue_ = {"master2"};                             // DS:4E2A
        else queue_ = {"part03" + v, name, "part04" + v};                 // DS:4D90, 4DB2, 4DCE
        if (skipPart03 && mode_ != 3) queue_.erase(queue_.begin());       // a key: seg7:44D4
        voice(queue_.front());
        queue_.erase(queue_.begin());
        break;
    }
    }
}

void StageView::update(Uint32 now) {
    if (!active_) return;
    const int pass = passes(now);
    if (stage_ == Stage::Pull || stage_ == Stage::Search) {
        // seg7:3CE4: the lever's frame 9 with countdown 1 arms the light (3CFA) and plays
        // Hebel01 (DS:4D5C); the same pass goes on to seg7:3D35, which counts it. Until the
        // 20th jump every 4th pass, then slower (wait > jumps - 16).
        const int armPass = stage_ == Stage::Pull ? scenePassAt(kPull, 9, 1) : -1;
        for (; lastPass_ < pass; ++lastPass_) {
            if (!light_.armed() && armPass >= 0 && lastPass_ >= armPass) {
                light_.arm();
                if (sound_) sound_->play(2, 4); // Hebel01 (DS:4D5C)
            }
            if (players_) light_.pass(board_, *players_);
        }
    }
    switch (stage_) {
    case Stage::Intro: // mode 3: Master1 ends (seg7:4795) -> Brussels lit (4874), Master2 (493B)
        if (voiceDone(now, 1500)) enter(mode_ == 3 ? Stage::Final : Stage::Pull, now);
        break;
    case Stage::Pull:
        if (pass >= sceneLength(kPull)) enter(Stage::Search, now); // the light keeps its count
        break;
    case Stage::Search: // seg7:3F28: when Part02 has played out
        if (voiceDone(now, 3000)) enter(Stage::Final, now);
        break;
    case Stage::Final:
        if (voiceDone(now, 800)) {
            if (queue_.empty()) active_ = false;
            else {
                stageStart_ = now;
                voice(queue_.front());
                queue_.erase(queue_.begin());
            }
        }
        break;
    }
}

void StageView::draw(Uint32 now) {
    if (!active_) return;
    const SDL_Rect window{(canvasWidth_ - kWindowW) / 2, (canvasHeight_ - kWindowH) / 2 - lift(), kWindowW, kWindowH};
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer_, &window);
    drawWindowBorder(renderer_, borderSprites_, window, BorderSize::Thin); // seg6:1A68 (ZIEL seg7:5084, SIEG 839C, BILANZ seg8:A7D7)
    const int ox = window.x + (kWindowW - kWidth) / 2, oy = window.y + (kWindowH - kHeight) / 2;
    const SDL_Rect area{ox, oy, kWidth, kHeight};
    SDL_RenderCopy(renderer_, background_.get(), nullptr, &area);
    SDL_RenderSetClipRect(renderer_, &area);
    const int t = passes(now);
    const SceneRecord& master = stage_ == Stage::Pull ? kPull : stage_ == Stage::Search ? kHold : kSpeaking;
    drawSceneFrame(renderer_, frames_, sceneFrame(master, t), ox + master.x, oy + master.y);
    drawSceneFrame(renderer_, frames_, sceneFrame(kFoot, t), ox + kFoot.x, oy + kFoot.y);
    if (stage_ != Stage::Pull) drawSceneFrame(renderer_, frames_, sceneFrame(kLever, t), ox + kLever.x, oy + kLever.y);
    if (light_.light() >= 0) { // seg7:3D84: no light before the first jump
        const Field& f = board_.fields[size_t(light_.light())];
        drawSceneFrame(renderer_, frames_, sceneFrame(kLight, t), ox + f.x + kLightX, oy + f.y + kLightY);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
}

} // namespace dtvr
