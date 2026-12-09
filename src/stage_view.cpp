// SPDX-License-Identifier: GPL-3.0-only
#include "stage_view.hpp"
#include "texture_upload.hpp"

#include "scene.hpp"

#include <cctype>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

constexpr int kWidth = 480, kHeight = 360, kWindowW = 0x1F0, kWindowH = 0x178;
constexpr int kVoiceChannel = 0;
// Not in rally.exe: a voice counts as ended after 120 s (above the longest ZIELSUCH voice,
// Master1 with 79.3 s), so a stalled audio device cannot hold the scene forever.
constexpr int kVoicePassLimit = 120000 / int(kSceneStepMs);
// RECOMP: a following client makes the host's passes of one host frame at once; a bound per
// frame only against a corrupt record (the host makes about one per 20 ms).
constexpr int kFollowPassLimit = 1000;
constexpr int kLightX = 0xB0, kLightY = 0x24; // seg7:3DEF / 3E0C: field cell + offset

const SceneRecord& kFoot = kBilanzFoot;   // DS:4798 (record 1, seg7:39B5)
const SceneRecord& kLever = kBilanzLever; // DS:4AE8 (record 2, seg7:3A36)
const SceneRecord kLight{0, 0, 0, 1, {"licht1", "licht2"}};  // DS:4782 (delay 0: every pass)

} // namespace

StageView::StageView(SDL_Renderer* renderer, const fs::path& root, char language, const int& canvasWidth, const int& canvasHeight,
                     const Board& board, const std::vector<Town>& towns)
    : renderer_(renderer), root_(root), language_(language), canvasWidth_(canvasWidth), canvasHeight_(canvasHeight), board_(board),
      towns_(towns) {}

bool StageView::start(int mode, int variant, int destination, const LightRule& rule, SoundPlayer* sound, Uint32 now) {
    active_ = false;
    const fs::path butt("butt");
    Surface scene = loadBmp(findCaseInsensitive(root_, butt / "club_map.bmp")); // DS:4D19
    if (!scene || !scene->format->palette) return false;
    background_.reset(createTexture(renderer_, scene.get()));
    frames_.clear();
    // DS:4C90: hebel, smstep, red_foot, redet, sm_rlyy, licht (smstep has no record here).
    for (const char* file : {"ziel/hebel.sbs", "intro/red_foot.sbs", "intro/redet.sbs", "intro/sm_rlyy.sbs", "ziel/licht.sbs"})
        loadSbsTextures(renderer_, findCaseInsensitive(root_, butt / "sbs" / file), scene->format->palette, frames_, 0xFF);
    if (sync_.empty()) sync_ = loadVoiceSync(root_, language_);
    mode_ = mode;
    variant_ = variant;
    destination_ = destination;
    sound_ = sound;
    // rally.exe's jumps draw from the game's rand() (seg7:3D75 -> seg5:1E2C); how many
    // there are depends on the voice Part02's playback (state 3 at seg7:3F28) and on a
    // key (seg7:45E4), so the recomp gives them a presentation generator of their own and
    // keeps the game's numbers apart (docs/formats.md "Stage announcement light").
    players_ = rule.players;
    lightSeed_ = rule.seed != 0 ? rule.seed : now | 1u;
    light_.reset(rule.start, rule.reached, rule.mask, lightSeed_);
    active_ = background_ != nullptr && destination >= 0;
    if (!active_) return false;
    pass_ = lightSetPass_ = 0;
    following_ = rule.followHost;
    nextPass_ = started_ = now;
    voiceSync_ = nullptr;
    voiceOn_ = false;
    show_.start(mode, following_);
    voice(voiceName(mode == 3 ? AnnounceShow::Voice::Master1 : AnnounceShow::Voice::Part01)); // seg7:3B88 / 46FD
    return true;
}

std::string StageView::voiceName(AnnounceShow::Voice v) const {
    const std::string variant(1, char('a' + variant_));
    switch (v) {
    case AnnounceShow::Voice::Part01: return "part01" + variant; // DS:4D3A
    case AnnounceShow::Voice::Part02: return "part02" + variant; // DS:4D6E
    case AnnounceShow::Voice::Part03: return "part03" + variant; // DS:4D90
    case AnnounceShow::Voice::Part04: return "part04" + variant; // DS:4DCE
    case AnnounceShow::Voice::Master1: return "master1";         // DS:4DF0
    case AnnounceShow::Voice::Master2: return "master2";         // DS:4E2A
    case AnnounceShow::Voice::Town: break;                       // DS:4DB2: seg7:4082..4140
    }
    int town = -1;
    const Field& f = board_.fields[size_t(destination_)];
    for (size_t t = 0; t < towns_.size(); ++t)
        if (towns_[t].x == f.x && towns_[t].y == f.y) town = int(t);
    std::string name = town >= 0 ? finishPhotoName(towns_[size_t(town)].name) : "";
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    return name;
}

void StageView::voice(const std::string& name) {
    voiceSync_ = findVoiceSync(sync_, name + ".wav"); // seg1:3579 looks up the sync record
    voicePass_ = pass_;
    voiceOn_ = true;
    if (sound_) sound_->playVoice(kVoiceChannel, findCaseInsensitive(root_, fs::path("butt") / languageDir(language_) / "voice" / "zielsuch" / (name + ".wav")));
    if (subtitles_) // seg6:64A5 below this window (0x1F0 x 0x178, centred by seg6:0000)
        subtitles_->voice(name + ".wav", SDL_Rect{(canvasWidth_ - kWindowW) / 2, (canvasHeight_ - kWindowH) / 2 - lift(), kWindowW, kWindowH},
                          SDL_GetTicks(), [this]() -> VoiceDevice {
                              return sound_ ? sound_->voiceDevice(kVoiceChannel) : VoiceDevice{};
                          });
}

class StageView::ShowIo : public AnnounceShow::Io {
public:
    explicit ShowIo(StageView& view) : v_(view) {}
    bool voicePlaying() override { // seg1:3E64; SoundPlayer::busy follows its TimerCount path too
        return v_.voiceOn_ && v_.sound_ && v_.sound_->busy(kVoiceChannel) && v_.pass_ - v_.voicePass_ < kVoicePassLimit;
    }
    bool talking() override { // seg1:4071 with the position of the current voice (0 once stopped)
        return v_.voiceOn_ && v_.voiceSync_ && voiceSyncTalking(*v_.voiceSync_, elapsed(), device());
    }
    bool cue() override { // seg1:414C
        return v_.voiceOn_ && v_.voiceSync_ && voiceSyncCue(*v_.voiceSync_, elapsed(), device());
    }
    void playVoice(AnnounceShow::Voice voice) override { v_.voice(v_.voiceName(voice)); }
    void playHebel() override { // %s\FX\HEBEL01.wav (DS:4D5C, base DS:72) through the voice path
        v_.voiceSync_ = findVoiceSync(v_.sync_, "hebel01.wav");
        v_.voicePass_ = v_.pass_;
        v_.voiceOn_ = true;
        if (v_.sound_) v_.sound_->playVoice(kVoiceChannel, findCaseInsensitive(v_.root_, fs::path("snd") / "fx" / "hebel01.wav"));
    }
    void stopVoice() override { // seg1:38B7: waveOutReset, DS:3E44 = 1
        if (v_.sound_) v_.sound_->stop(kVoiceChannel);
        v_.voiceOn_ = false;
    }
    void armLight() override { v_.light_.arm(); }
    void lightPass() override {
        if (v_.players_ && v_.light_.pass(v_.board_, *v_.players_)) v_.lightSetPass_ = v_.pass_;
    }
    void settleLight() override {
        v_.light_.settle(v_.destination_);
        v_.lightSetPass_ = v_.pass_;
    }

private:
    uint32_t elapsed() const { return uint32_t(v_.pass_ - v_.voicePass_) * kSceneStepMs; }
    // seg1:3F46's device path: the voice's played bytes (pauses with the focus).
    VoiceDevice device() const { return v_.sound_ ? v_.sound_->voiceDevice(kVoiceChannel) : VoiceDevice{}; }
    StageView& v_;
};

// The key handler itself (seg7:4D22 / 4D37) only repaints PLINFO (seg5:607B(-1)) and
// clears DS:A29C; the loop's key test (seg7:44B1 / 4B38) does the rest: the voice stops
// at once (seg1:38B7, or ZIEL's WM_DESTROY -> seg1:3C3B when the loop ends).
void StageView::skip(Uint32) {
    if (!active_) return;
    ShowIo io(*this);
    show_.key(io);
    if (show_.finished()) {
        if (sound_) sound_->stop(kVoiceChannel); // seg7:4CC2 -> 4E28 -> seg1:3C3B
        active_ = false;
    }
}

void StageView::update(Uint32 now) {
    if (active_) runPasses(now);
}

void StageView::followHost(const AnnounceProgress& host) {
    if (!active_ || !following_) return;
    show_.hostProgress(host);
    followPasses();
}

void StageView::followPasses() { // the host's loop as far as the host frame shown (AnnounceShow::followPass)
    ShowIo io(*this);
    for (int n = 0; active_ && n < kFollowPassLimit && show_.followPass(io); ++n) ++pass_;
    if (show_.finished()) { // the host's key ended it (seg7:46E3 / 4B38)
        if (sound_) sound_->stop(kVoiceChannel);
        active_ = false;
    }
}

void StageView::runPasses(Uint32 now) {
    if (following_) {
        followPasses();
        return;
    }
    ShowIo io(*this);
    // A pass takes at least 20 ms (seg6:0CDF(20)); after a stall the original goes on
    // with the next pass instead of catching up.
    for (int n = 0; active_ && n < 3 && int(now - nextPass_) >= 0; ++n) {
        nextPass_ += kSceneStepMs;
        show_.pass(io);
        ++pass_;
        if (show_.finished()) active_ = false; // seg7:46E8 / 4B85 -> the clean-up 4C28
    }
    if (int(now - nextPass_) > int(5 * kSceneStepMs)) nextPass_ = now;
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
    // Records in slot order (seg2:6F69): 0 the show master as the last pass left him,
    // 1 the foot, 2 the lever (cleared from the pull until Part04 or a key), 4 the light.
    const ShowRecord& m = show_.master();
    drawSceneFrame(renderer_, frames_, m.name(), ox + m.x, oy + m.y);
    const int t = int((now - started_) / kSceneStepMs); // the foot and lever have one frame each
    drawSceneFrame(renderer_, frames_, sceneFrame(kFoot, t), ox + kFoot.x, oy + kFoot.y);
    if (show_.leverShown()) drawSceneFrame(renderer_, frames_, sceneFrame(kLever, t), ox + kLever.x, oy + kLever.y);
    if (light_.light() >= 0) { // seg7:3D84: no light before the first jump
        // Its frame by the passes since it was set: frame 0, stepped in the same pass (seg2:6DCB).
        const Field& f = board_.fields[size_t(light_.light())];
        const int stepped = pass_ - 1 - lightSetPass_; // < 0: set by a key after the pass's step
        drawSceneFrame(renderer_, frames_, stepped < 0 ? kLight.frames[0] : sceneFrame(kLight, stepped), ox + f.x + kLightX,
                       oy + f.y + kLightY);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
}

} // namespace dtvr
