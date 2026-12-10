// SPDX-License-Identifier: GPL-3.0-only
#include "game_screen.hpp"

#include "busy_cursor.hpp"

#include "logo_view.hpp"

#include "scene.hpp"

#include "panel.hpp"
#include "sbs.hpp"
#include "worldmap.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <iostream>

namespace fs = std::filesystem;

namespace dtvr {

static_assert(RisikoView::kUnpaintedLight == Game::RisikoState::kUnpainted, "the Risiko creation paint");
namespace {

SDL_Rect toSdl(const ScreenRect& r) { return {r.x, r.y, r.w, r.h}; }

// Widescreen extension: full-canvas windows (PLAYER, OPTION) draw in their original
// coordinates inside the centred 4:3 stage; the game window shifts their mouse input.
class StageViewport {
public:
    StageViewport(SDL_Renderer* renderer, const ScreenLayout& layout) : renderer_(renderer), active_(layout.extra() != 0) {
        if (!active_) return;
        const SDL_Rect stage = toSdl(layout.stage());
        SDL_RenderSetViewport(renderer_, &stage);
    }
    ~StageViewport() { if (active_) SDL_RenderSetViewport(renderer_, nullptr); }
    StageViewport(const StageViewport&) = delete;
    StageViewport& operator=(const StageViewport&) = delete;
private:
    SDL_Renderer* renderer_;
    bool active_;
};

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

GameScreen::GameScreen(SDL_Renderer* renderer, const fs::path& root, const ScreenLayout& layout,
                       const Board& board, const std::vector<Town>& towns, const Game& game,
                       std::map<int, std::string> texts, char language)
    : renderer_(renderer), root_(root), language_(language), layout_(layout), board_(board), towns_(towns), game_(game),
      texts_(std::move(texts)), slot_(renderer, root), messages_(renderer, root, language, layout, texts_, text_),
      ownQuestion_(renderer, root, language, layout, texts_, text_),
      menu_(renderer, layout, text_, [this](const std::string& name) { return sprite(name); }),
      mouseControl_(renderer, [this](const std::string& name) { return sprite(name); }), film_(renderer, root), sight_(renderer, root, language, text_, layout.width, layout.height),
      cards_(renderer, root, language, layout), cardShop_(renderer, root, language, layout, texts_, text_), selectPlayer_(renderer, root, layout), flight_(renderer, root, layout, texts_, text_), nails_(renderer, root, layout, texts_, text_), invest_(renderer, root, layout, texts_, text_), risiko_(renderer, root, layout),
      estates_(renderer, layout, texts_, text_,
               [this](const std::string& name) {
                   SDL_Texture* t = name.rfind("PFEIL", 0) == 0 ? find(buyKeyed_, name) : find(buySprites_, name);
                   return t ? t : sprite(name);
               }, language),
      slots_(saveDirectory(layout.edition), layout.edition),
      save_(renderer, layout, texts_, text_, [this](const std::string& name) { return find(lsSprites_, name); }),
      join_(renderer, layout, texts_, text_, [this](const std::string& name) { return find(lsSprites_, name); }),
      stat_(renderer, root, layout, texts_, text_),
      setup_(renderer, root, layout, text_),
      stages_(renderer, root, layout, texts_, text_),
      overview_(renderer, root, layout, board, [this](const std::string& name) { return sprite(name); }),
      settings_(loadSettings(defaultSettingsFile())), options_(renderer, root, language, layout, text_),
      finish_(renderer, root, language, layout.width, layout.height), victory_(renderer, root, language, layout.width, layout.height),
      balance_(renderer, root, language, layout.width, layout.height),
      stage_(renderer, root, language, layout.width, layout.height, board, towns), subtitles_(renderer, root, language, text_, texts_),
      intro_(renderer, root, language, layout.width, layout.height) {
    stage_.setSubtitles(&subtitles_);
    messages_.setSprites([this](const std::string& name) { return sprite(name); });
    ownQuestion_.setSprites([this](const std::string& name) { return sprite(name); });
    stage_.setSprites([this](const std::string& name) { return sprite(name); });
    balance_.setSprites([this](const std::string& name) { return sprite(name); });
    victory_.setSprites([this](const std::string& name) { return sprite(name); });
    finish_.setSprites([this](const std::string& name) { return sprite(name); });
    intro_.setSprites([this](const std::string& name) { return sprite(name); });
    stages_.setSprites([this](const std::string& name) { return sprite(name); });
    invest_.setSprites([this](const std::string& name) { return sprite(name); });
    stat_.setSprites([this](const std::string& name) { return sprite(name); });
    selectPlayer_.setSprites([this](const std::string& name) { return sprite(name); });
    nails_.setSprites([this](const std::string& name) { return sprite(name); });
    flight_.setSprites([this](const std::string& name) { return sprite(name); });
    risiko_.setSprites([this](const std::string& name) { return sprite(name); });
    sight_.setSprites([this](const std::string& name) { return sprite(name); });
    film_.setSprites([this](const std::string& name) { return sprite(name); });
    subtitles_.setSprites([this](const std::string& name) { return sprite(name); });
    balance_.setSubtitles(&subtitles_);
    sight_.setDac(&dac_), options_.setDac(&dac_), slot_.setDac(&dac_); // windows shown over the cycling map
    finish_.setDac(&dac_), victory_.setDac(&dac_); // ZIEL / SIEG: the DAC's last phase
    seenSpin_ = game.spinSerial();
    shownField_.fill(-1);
    std::cout << "Schrift: " << text_.fontDescription() << "\n";
    text_.setSmoothing(settings_.textSmoothing);
    // SBS frames (seg6:406D looks them up by name in all loaded files): the panel
    // set of the resolution and the vehicles of the drivers in play (<letter>.sbs).
    loadSprites(fs::path("sbs") / (std::to_string(layout_.artDir) + "_assort.sbs"));
    loadSprites(fs::path("sbs") / "assorted.sbs"); // MENUN / MENUG of the menu window
    loadSprites(fs::path("sbs") / "buy.sbs", buySprites_); // town dialog (DS:3FCC, seg1:4C45)
    loadSprites(fs::path("sbs") / "buy.sbs", buyKeyed_, 0xFF); // the header arrows via seg2:9497(…, 0xFF)
    loadSprites(fs::path("sbs") / "ls.sbs", lsSprites_);   // save dialog (DS:8081)
    for (int form = 0; form < 3; ++form) // Dr. Drago (DS:3DB6 ff.), one file per form (seg2:9BAE)
        loadSprites(fs::path("sbs") / kDragoFiles[form], dragoSprites_[size_t(form)]);
    loadDriverSprites();
}

void GameScreen::loadDriverSprites() {
    dragoVehicle_.reset(); // a started or loaded game places Dr. Drago anew (seg2:9C97)
    dragoTrailFeed_.clear();
    panelPainted_ = false;
    panelDistance_.reset();
    // seg5:6AB2 reads +0x3E, which a started or loaded game holds as the player's field. The
    // vehicles may already stand there (a network host's game was loaded and drawn before
    // the lobby's start, round mp-net-parity2): no placement follows, so it is noted here.
    for (int p = 0; p < kPlayerSlots; ++p)
        if (game_.players()[size_t(p)].status) panelDistance_.placed(p, game_.playerField(p));
    balloon_.finish(), balloonZoom_ = false, balloonAnimKey_ = -1, balloonSeen_ = game_.carryEvent().serial;
    dragoHolderSeen_ = -1;
    // RECOMP: forget the last game's centring in this process, so the zoom (zoomFactor) does
    // not come from its player; the next advanceVehicles centres zoom and origin together.
    centredTurn_ = -1, originSet_ = false;
    ensureDriverSprites();
}

// The vehicle sets of every slot in play (<letter>.sbs), loaded once. Also from the draw path:
// a network client's game gets its slots from the host's snapshot after the start (recomp).
void GameScreen::ensureDriverSprites() {
    for (int p = 0; p < kPlayerSlots; ++p) {
        if (!game_.players()[size_t(p)].status || driverSetTried_[size_t(p)]) continue;
        const std::string letter(1, kPortraitLetters[p]);
        driverSetTried_[size_t(p)] = true;
        if (find(sprites_, letter + "R1")) continue; // already loaded
        loadSprites(fs::path("sbs") / (std::string(1, char(std::tolower(kPortraitLetters[p]))) + ".sbs"));
        if (!find(sprites_, letter + "R1")) std::cerr << "Fahrzeug von Platz " << p + 1 << " fehlt (" << letter << ".sbs)\n";
    }
}

SDL_Texture* GameScreen::find(SpriteSet& set, const std::string& name) {
    auto it = set.find(upper(name));
    return it == set.end() ? nullptr : it->second.get(dac_);
}

void GameScreen::loadSprites(const fs::path& relative, SpriteSet& into, int transparent) {
    const fs::path file = findCaseInsensitive(root_, relative);
    const fs::path paletteFile = findCaseInsensitive(root_, fs::path("bmp") / std::to_string(layout_.artDir) / "info.bmp");
    if (file.empty() || paletteFile.empty()) { std::cerr << "SBS fehlt: " << relative.string() << "\n"; return; }
    const auto palette = loadBmp(paletteFile); // the game palette (identical in all bitmaps checked)
    for (const SbsFrame& frame : parseSbs(readFile(file)).frames) {
        Surface surface(SDL_CreateRGBSurfaceWithFormat(0, frame.width, frame.height, 8, SDL_PIXELFORMAT_INDEX8),
                        SDL_FreeSurface);
        if (!surface || !palette->format->palette) continue;
        SDL_SetSurfacePalette(surface.get(), palette->format->palette);
        for (int y = 0; y < frame.height; ++y)
            std::copy_n(&frame.pixels[size_t(y) * frame.width], frame.width,
                        static_cast<uint8_t*>(surface->pixels) + y * surface->pitch);
        SDL_SetColorKey(surface.get(), SDL_TRUE, Uint32(transparent)); // index 0 for SBS frames
        into.emplace(upper(frame.name), DacTexture(renderer_, std::move(surface)));
    }
}

SDL_Texture* GameScreen::sprite(const std::string& name) {
    return find(sprites_, name); // rally.exe asks for "zahl_0", the file holds "ZAHL_0"
}

SDL_Texture* GameScreen::art(const fs::path& relative) {
    const std::string key = relative.generic_string();
    if (auto it = art_.find(key); it != art_.end()) return it->second.get(dac_);
    DacTexture texture;
    const fs::path path = findCaseInsensitive(root_, relative);
    if (!path.empty()) texture = DacTexture(renderer_, loadBmp(path));
    else std::cerr << "Grafik fehlt: " << key << "\n";
    return art_.emplace(key, std::move(texture)).first->second.get(dac_);
}

MapViewSize GameScreen::viewSize() const {
    const int z = zoomFactor();
    return MapViewSize{layout_.viewport.w / z, layout_.viewport.h / z, z == 2};
}

const Notice* GameScreen::nextNotice() const {
    return messages_.open() ? messages_.front() : game_.peekNotice(noticeLimit_);
}

int GameScreen::turnPlayer() const {
    if (balloon_.active()) return balloonTurn_; // seg3:2CFC: nextPlayer after the flight
    if (wipeTurn_ >= 0 && seasonWipe_.active(wipeNow())) return wipeTurn_; // seg2:0407 comes after the wipe
    const Notice* n = nextNotice();
    return n && n->started >= 0 ? n->started : game_.currentPlayer();
}

int GameScreen::shownPlayer() const {
    if (balloon_.active()) return balloonTurn_;
    if (wipeShown_ >= 0 && seasonWipe_.active(wipeNow())) return wipeShown_;
    const Notice* n = nextNotice();
    return n && n->candidate >= 0 ? n->candidate : game_.currentPlayer();
}

void GameScreen::centreOnPlayer() {
    const int p = turnPlayer();
    centredTurn_ = p;
    if (p < 0) return;
    const Field& f = board_.fields[size_t(game_.playerField(p))];
    SDL_Point at{f.x * WorldMap::kTile, f.y * WorldMap::kTile};
    if (shownField_[size_t(p)] >= 0) at = shown_[size_t(p)];
    origin_ = centredOrigin(at.x, at.y, viewSize()); // seg6:3064 with the vehicle position
    originSet_ = true;
}

void GameScreen::eventFocus(int cellX, int cellY) {
    if (cellX < 0 || cellY < 0) {
        if (!focus_.active) return;
        origin_ = focus_.saved;                                  // DS:956A / 9568 restored
        originSet_ = focus_.savedSet;
        focus_ = EventFocus{};
        return;
    }
    if (focus_.active && focus_.x == cellX && focus_.y == cellY) return;
    if (!focus_.active) {
        focus_.saved = origin_;
        focus_.savedSet = originSet_;
        // seg6:2E54(2) raises DS:9C70 to 1 without storing it in a player's +0x15
        // (seg6:2EBD..2EE5; only mode 3 stores, 2E7C..2E8D); seg6:2E54(1) lowers it again
        // when it was raised, back to the value before (zoomFactor while focus_.active).
        focus_.active = true;
    }
    focus_.x = cellX;
    focus_.y = cellY;
    origin_ = centredOrigin(cellX * WorldMap::kTile, cellY * WorldMap::kTile, viewSize()); // seg6:3064(x << 4, y << 4)
    originSet_ = true;
}

void GameScreen::startEventScene(const EventScene& scene, int cellX, int cellY, int corner, Uint32 now) {
    if (!sceneFrames_.count(scene.file)) loadSprites(fs::path("sbs") / scene.file, sceneFrames_[scene.file]);
    scene_ = &scene;
    const MapViewSize view = viewSize(); // zoomed in and centred already (seg6:2E54(2), seg6:3064)
    sceneSteps_ = eventSceneTimeline(scene, cellX, cellY, corner, view.width, view.height, origin_.y * WorldMap::kTile);
    sceneCamera_ = 0;
    sceneStart_ = now;
}

bool GameScreen::eventSceneActive(Uint32 now) const {
    if (!scene_) return false;
    const Uint32 length = Uint32(sceneSteps_.size()) * kSceneStepMs; // waits are empty steps
    return now - sceneStart_ < length;
}

void GameScreen::layoutChanged() {
    origin_ = clampOrigin(origin_, viewSize());
    const TilePoint around = clampOrigin(TilePoint{surroundOrigin_.x, surroundOrigin_.y}, viewSize());
    surroundOrigin_ = SDL_Point{around.x, around.y};
}

void GameScreen::tickPresentation(Uint32 realNow, bool paused) {
    // While a computer is the current player its own tempo applies (if faster).
    const int p = game_.currentPlayer();
    const int rate = p >= 0 && game_.isComputer(p) ? std::max(settings_.animationTempo, settings_.computerTempo)
                                                   : settings_.animationTempo;
    if (clock_.rate() != rate) clock_.setRate(rate, realNow);
    clock_.setPaused(paused, realNow);
    clock_.update(realNow);
    if (animClock_.rate() != settings_.animationTempo) animClock_.setRate(settings_.animationTempo, realNow);
    animClock_.setPaused(paused, realNow);
    animClock_.update(realNow);
}

void GameScreen::updateSeasonWipe(Uint32 realNow) {
    if (game_.seasonChanges() == seasonChangesSeen_) return;
    seasonChangesSeen_ = game_.seasonChanges();
    // seg5:186A returns non-zero only for a new tile directory (DS:2CA, Game::loadedSeason,
    // which follows [Setup] Colorcycle), and not before the first map is loaded.
    if (worldSeason_ >= 0 && game_.loadedSeason() != worldSeason_) {
        seasonWipe_.start(realNow);
        wipeShown_ = drawnShown_, wipeTurn_ = drawnTurn_; // the panel stays as last drawn
    }
}

void GameScreen::advanceVehicles(Uint32 now) {
    // seg8:1624 wipes the season in before the turn start seg2:0407 centres the view.
    updateSeasonWipe(wipeNow());
    const bool wiping = seasonWipe_.active(wipeNow());
    if (eventSceneActive(sceneNow())) { // Nessie: seg6:3064 on Loch Ness, then on the place
        const size_t pass = std::min(size_t((sceneNow() - sceneStart_) / kSceneStepMs), sceneSteps_.size() - 1);
        for (; sceneCamera_ <= pass; ++sceneCamera_) {
            const SceneStep& step = sceneSteps_[sceneCamera_];
            if (step.recentre) origin_ = centredOrigin(step.camera.x, step.camera.y, viewSize());
            if (step.sound && sound_) // seg1:2D40(7, "<data>\snd\<name>", loops): WaveMix channel 7
                sound_->playFile(7, findCaseInsensitive(root_, fs::path("butt") / "snd" / step.sound), step.soundLoops);
        }
    }
    const Uint32 elapsed = advanced_ ? now - lastAdvance_ : 0;
    int ticks = 0;
    if (frameClock_) { // a network game: the passes on whole multiples of the host's clock
        ticks = advanced_ ? std::max(0, int(now / kVehicleTickMs) - int(lastAdvance_ / kVehicleTickMs)) : 0;
        carry_ = now % kVehicleTickMs;
    } else {
        carry_ += elapsed;
        ticks = int(carry_ / kVehicleTickMs);
        carry_ %= kVehicleTickMs;
    }
    passesSince_ = advanced_ ? lastAdvance_ : now;
    lastAdvance_ = now;
    advanced_ = true;
    const int dragoLead = prepareDragoPasses(ticks); // game_screen_drago.cpp
    advanceBalloon(); // seg3:28ED runs its own frames: no drive, no Dr. Drago (seg2:1C37)
    for (int p = 0; p < kPlayerSlots; ++p)
        if (game_.players()[size_t(p)].status && !balloon_.active()) driveVehicle(p, ticks, now);
    // The balloon's passes (seg3:2A41 / 2BB3) call seg2:4F7D, so Dr. Drago's frames go on
    // (seg2:AF38), but nothing drives him (seg2:1C37 does not run).
    const SDL_Point dragoBefore{dragoVehicle_.x(), dragoVehicle_.y()};
    if (!balloon_.active()) advanceDrago(dragoLead + ticks);
    else animateDrago();
    if (trace_ && dragoVehicle_.placed() && (dragoVehicle_.x() != dragoBefore.x || dragoVehicle_.y() != dragoBefore.y)) {
        const int h = game_.drago().holder;
        std::cerr << "TRACE drago pres=" << now << " first=" << passesSince_ / kVehicleTickMs << " ticks=" << ticks
                  << " lead=" << dragoLead << " at=" << dragoVehicle_.x() << "," << dragoVehicle_.y();
        if (h >= 0 && h < kPlayerSlots) std::cerr << " holder=" << shown_[size_t(h)].x << "," << shown_[size_t(h)].y;
        std::cerr << "\n";
    }
    // seg2:044E at a player change and seg2:64E5 at a spin centre on the player.
    if (!wiping && !balloon_.active() && (game_.turnSerial() != seenTurn_ || game_.spinSerial() != seenCentreSpin_ || !originSet_
                    || (turnPlayer() != centredTurn_ && !focus_.active))) {
        if (game_.turnSerial() != seenTurn_) {
            viewStop_ = false, viewPassed_ = SDL_Point{-1, -1};
            panelDistance_.repaintAll(); // seg2:0462: seg5:607B(-1) at the turn start
        }
        seenTurn_ = game_.turnSerial();
        seenCentreSpin_ = game_.spinSerial();
        centreOnPlayer();
    }
    updateTurnLabel(wiping, false);
}

// seg2:048A sets DS:9AD0 = 0xFF, so the drive's first pass of the turn takes the stop path
// on the start field and seg2:20CF -> 5AA8 fills DS:B632 with it. nextPlayer seg2:07EF runs
// the events' messages (seg8:1624) before that turn start (seg2:0407), so the label waits
// while a message of the turn before is shown (turnPlayer(), Notice::started): set at the
// turn change it kept the last player's field ("Karten-Feld") for the new turn (round
// mp-net-parity6; a network client, whose message came later, showed the new one).
// RECOMP, a network client (protocol 22): its window learns of a message after the state
// that changed the turn, so it also waits until the host's turn start has set the label.
// `standingOnly`: the turn counts as started only with the vehicle standing on its field (the
// start field of seg2:048A's first pass); otherwise the frame logic takes it later.
void GameScreen::updateTurnLabel(bool wiping, bool standingOnly) {
    const bool hostStarted = !hostLabelTurn_ || *hostLabelTurn_ >= game_.turnSerial();
    if (!wiping && !balloon_.active() && game_.turnSerial() != labelTurn_ && turnPlayer() == game_.currentPlayer()
        && hostStarted) {
        const int p = turnPlayer();
        const bool moving = p >= 0 && vehicleMoving(p);
        if (standingOnly && moving) return;
        labelTurn_ = game_.turnSerial();
        if (p >= 0 && !moving) labelField_ = game_.playerField(p);
    }
}

// RECOMP (round mp-net-parity11, Z4_risH / Z4_cTschuessB): the host's label turn comes with
// its frame's input part, after this window's frame logic (GameWindow::followHost). The host
// set its label in that frame's logic, before it drew the turn's first ONFIELD; set here at
// once, the client's first ONFIELD shows the same field line (it kept the last one a frame).
// Only with the vehicle standing on its field (the host's turn start, seg2:048A -> 20CF ->
// 5AA8): this runs before the frame logic, where a client's vehicle may still be on its way
// there (after a resume, before its drive caught up); marking the turn then kept the last
// field line for the whole turn (tester, Z6_pfN). The frame logic takes that case as before.
// The wipe is asked on the same clock as in advanceVehicles (updateSeasonWipe).
void GameScreen::followLabelTurn(int hostTurn) {
    hostLabelTurn_ = hostTurn;
    updateTurnLabel(seasonWipe_.active(wipeNow()), true);
}

SDL_Point GameScreen::vehicleTarget(int player) const {
    // In front of a barrier or an obstacle the vehicle stands on the road (seg2:2246).
    if (player == game_.currentPlayer() && game_.barrierStopCell().x >= 0) { // also while asked (seg2:24A6)
        const SDL_PointLike c = game_.barrierStopCell();
        return SDL_Point{c.x * WorldMap::kTile, c.y * WorldMap::kTile};
    }
    const Field& f = board_.fields[size_t(game_.playerField(player))];
    return SDL_Point{f.x * WorldMap::kTile, f.y * WorldMap::kTile};
}

bool GameScreen::vehicleMoving(int player) const {
    if (player < 0 || shownField_[size_t(player)] < 0) return false;
    const SDL_Point target = vehicleTarget(player), at = shown_[size_t(player)];
    return at.x != target.x || at.y != target.y;
}

void GameScreen::applySettings(const Settings& settings) {
    settings_ = settings;
    text_.setSmoothing(settings_.textSmoothing);
    worldSeason_ = -1; // reload the world with or without the Views tiles
    std::string error;
    if (!saveSettings(defaultSettingsFile(), settings_, error)) std::cerr << "Optionen: " << error << "\n";
}

bool GameScreen::startFinish(int field, int player, Uint32 now, bool followHost) {
    int town = -1;
    if (field >= 0)
        for (size_t t = 0; t < towns_.size(); ++t)
            if (towns_[t].x == board_.fields[size_t(field)].x && towns_[t].y == board_.fields[size_t(field)].y) town = int(t);
    if (town < 0 || player < 0 || player >= kPlayerSlots) return false;
    if (!finish_.start(kPortraitLetters[player], towns_[size_t(town)].name, now, followHost)) return false;
    // seg7:2C48: butt/snd/z.wav through seg1:3579, the voice path (waveOut, WaveMix off)
    if (sound_) sound_->playVoice(0, findCaseInsensitive(root_, fs::path("butt") / "snd" / "z.wav"));
    return true;
}

void GameScreen::prepareSubtitles() {
    // [Setup] Subtitle (DS:B5DF); seg1:2BFA / 2C57 force it on without a wave device.
    subtitles_.setEnabled(settings_.subtitle != 0 || sound_ == nullptr);
    subtitles_.close();
}

bool GameScreen::startAnnouncement(int mode, int variant, Uint32 now, uint32_t seed, bool followHost) {
    prepareSubtitles();
    StageView::LightRule rule;
    rule.start = game_.announceLightStart();
    rule.reached = game_.announceLightReached();
    rule.mask = game_.routeMaskForDisplay();
    rule.players = &game_.players();
    rule.seed = seed;
    rule.followHost = followHost;
    return stage_.start(mode, variant, game_.destination(), rule, sound_, now);
}

bool GameScreen::startBalance(Uint32 now, BalanceView::Commands commands, bool followHost) {
    prepareSubtitles();
    // The board reads the players' values when it is painted (seg8:9B93); they do not
    // change while the show runs, so they are taken once here.
    std::array<BalanceSheet, kPlayerSlots> sheets;
    for (int p = 0; p < kPlayerSlots; ++p) sheets[size_t(p)] = balanceSheet(game_, p, texts_);
    balance_.setBoard(std::move(sheets), balanceGraph(game_));
    balance_.setText(&text_);
    return balance_.start(game_.balanceIntro(), game_.balanceEntries(), game_.balanceClosing(), game_.humansLeft(),
                          sound_, now, std::move(commands), followHost);
}

bool GameScreen::startIntro(MsRandom& random, Uint32 now) {
    prepareSubtitles();
    return intro_.start(sound_, &subtitles_, settings_.subtitle != 0 || sound_ == nullptr, random, now);
}

bool GameScreen::startVictory(Uint32 now, bool followHost) {
    if (!victory_.start(game_.ranking(), now, followHost)) return false;
    prepareSubtitles();
    victory_.setLift(subtitles_.enabled() ? 22 : 0);
    constexpr int w = 0x1F0, h = 0x178; // seg7:738D
    VoiceDeviceQuery device;
    if (sound_) device = [this] { return sound_->voiceDevice(0); };
    victory_.setVoiceDevice(device);
    subtitles_.voice("sieg.wav", SDL_Rect{(layout_.width - w) / 2, (layout_.height - h) / 2 - victory_.lift(), w, h}, now,
                     device);
    // seg7:7BAB: "%s\%c\VOICE\SIEG\SIEG.WAV" (seg1:3579)
    if (sound_) sound_->playVoice(0, findCaseInsensitive(root_, fs::path("butt") / languageDir(language_) / "voice" / "sieg" / "sieg.wav"));
    return true;
}

void GameScreen::updateSubtitles(Uint32 now) {
    if (intro_.active()) return; // the intro polls its own (IntroView::update)
    if (victory_.active() || balance_.active() || stage_.active()) subtitles_.update(now);
    else subtitles_.close(); // seg6:6554 with the window
}

void GameScreen::toggleZoom() {
    const int p = game_.currentPlayer();
    if (p >= 0) zoom_[size_t(p)] = !zoom_[size_t(p)];
    centreOnPlayer(); // seg4:0883 / 0966 -> seg2:3216
}

int GameScreen::zoomFactor() const {
    // DS:9C70 + 1: the zoom of the player of the last turn start, or 1 at an event place
    // (eventFocus). seg2:0407 sets DS:9C70 (0431) and centres (044E -> seg6:3064 -> 2B19)
    // with no message pump between them, and the zoom key does the same (seg4:0891 /
    // 0968 seg6:2E54(3), then 08A7 / 097E seg2:3216): the zoom changes with the origin,
    // so it is the zoom of the player the view was last centred for (centredTurn_). With
    // turnPlayer() the window drew one frame with the new zoom around the old origin when
    // the turn player changed after the frame's centring (round mp-net-zoom-frame).
    return viewZoomFactor(zoom_.data(), int(zoom_.size()), viewZoomPlayer(centredTurn_, turnPlayer()),
                          focus_.active || balloonZoom_);
}

void GameScreen::startSurroundings() {
    const SDL_Point o = viewOrigin(); // seg6:3CC5: from the current origin
    surroundOrigin_ = {o.x / WorldMap::kTile, o.y / WorldMap::kTile};
    surroundings_ = true;
    surroundShownAt_ = SDL_GetTicks(); // seg6:3CDF: seg6:3A14(1)
}

void GameScreen::moveSurroundings(TilePoint target) {
    // seg6:3CF0: a target that differs from the origin (before the clamp) hides the edge
    // arrows (3D06), moves (3D1C), clamps (3D2A), shows them again (3D40) and restarts the
    // blink count (3D80), also when the clamp leaves the origin where it was.
    if (target.x == surroundOrigin_.x && target.y == surroundOrigin_.y) return;
    const TilePoint o = clampOrigin(target, viewSize());
    surroundOrigin_ = SDL_Point{o.x, o.y};
    surroundShownAt_ = SDL_GetTicks();
}

bool GameScreen::handleSurroundings(const SDL_Event& event) {
    if (!surroundings_) return false;
    // Umfeld holds focus and capture on the map window (seg6:3CAD / 3CB9): every key and
    // mouse message goes to its procedure seg6:1681 (dispatch seg6:1A00), which has no
    // WM_MOUSEMOVE, button-up or timer case; the loop seg6:3CE7 reads no cursor.
    const MapViewSize view = viewSize(); // seg6:2EE9: halved with zoom
    auto move = [&](int dx, int dy) {
        moveSurroundings(surroundingsMoveTarget(TilePoint{surroundOrigin_.x, surroundOrigin_.y}, dx, dy, view));
    };
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT) {
        surroundings_ = false; // WM_RBUTTONDOWN seg6:176E: clears DS:169C (seg6:1777)
        return true;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        // WM_LBUTTONDOWN seg6:1798: client coordinates / (DS:9C70 + 1); only the edge
        // strips move the target, a click elsewhere (or outside the map) does nothing.
        const int x = event.button.x - layout_.mapClient().x, y = event.button.y - layout_.mapClient().y;
        if (x >= 0 && y >= 0) { // captured clicks left / above the client fail every strip test
            const int z = zoomFactor();
            moveSurroundings(surroundingsClickTarget(TilePoint{surroundOrigin_.x, surroundOrigin_.y}, x / z, y / z, view));
        }
        return true;
    }
    if (event.type == SDL_KEYDOWN) { // seg6:1906 -> 1991 (Windows virtual-key codes)
        SDL_Keycode key = event.key.keysym.sym;
        // Windows sends the numeric pad as VK_RETURN / arrows with NumLock off and as
        // VK_NUMPADn (0x60+, no case at seg6:1991) with NumLock on.
        const bool numLock = (event.key.keysym.mod & KMOD_NUM) != 0;
        switch (key) {
        case SDLK_KP_ENTER: key = SDLK_RETURN; break;
        case SDLK_KP_4: key = numLock ? SDLK_UNKNOWN : SDLK_LEFT; break;
        case SDLK_KP_8: key = numLock ? SDLK_UNKNOWN : SDLK_UP; break;
        case SDLK_KP_6: key = numLock ? SDLK_UNKNOWN : SDLK_RIGHT; break;
        case SDLK_KP_2: key = numLock ? SDLK_UNKNOWN : SDLK_DOWN; break;
        default: break;
        }
        switch (key) {
        case SDLK_RETURN: case SDLK_ESCAPE: case SDLK_SPACE: surroundings_ = false; break; // 0x0D/1B/20: seg6:1985
        case SDLK_LEFT: case SDLK_4: move(-1, 0); break;  // 0x25 / '4' 0x34: seg6:1969
        case SDLK_UP: case SDLK_8: move(0, -1); break;    // 0x26 / '8' 0x38: seg6:1915
        case SDLK_RIGHT: case SDLK_6: move(1, 0); break;  // 0x27 / '6' 0x36: seg6:1931
        case SDLK_DOWN: case SDLK_2: move(0, 1); break;   // 0x28 / '2' 0x32: seg6:194D
        default: break;
        }
        return true;
    }
    // The capture swallows the remaining mouse input (motion, release, middle button).
    return event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP || event.type == SDL_MOUSEMOTION
        || event.type == SDL_MOUSEWHEEL;
}

SDL_Point GameScreen::viewOrigin() const {
    if (surroundings_) return {surroundOrigin_.x * WorldMap::kTile, surroundOrigin_.y * WorldMap::kTile};
    if (originSet_) return {origin_.x * WorldMap::kTile, origin_.y * WorldMap::kTile}; // DS:956A / 9568
    // Before the first centring: centred on the current player's field.
    constexpr int side = WorldMap::kSize * WorldMap::kTile;
    const int p = game_.currentPlayer();
    const Field& f = board_.fields[size_t(game_.playerField(p))];
    SDL_Point at{f.x * WorldMap::kTile, f.y * WorldMap::kTile};
    if (p >= 0 && shownField_[size_t(p)] >= 0) at = shown_[size_t(p)];
    const int cx = at.x + WorldMap::kTile / 2, cy = at.y + WorldMap::kTile / 2;
    const int w = layout_.viewport.w / zoomFactor(), h = layout_.viewport.h / zoomFactor();
    return {std::clamp(cx - w / 2, 0, side - w) / WorldMap::kTile * WorldMap::kTile,
            std::clamp(cy - h / 2, 0, side - h) / WorldMap::kTile * WorldMap::kTile};
}

// seg5:3BB9 every 50 ms (SetTimer 0x32, seg5:01EB): the ten colours from palette
// index 0x90 rotate by one (the last becomes the first) and are written to the DAC
// (seg5:2FB4) while [Setup] Colorcycle is on.
void GameScreen::cyclePalette(bool on) {
    if (!world_ || !world_->format->palette || world_->format->palette->ncolors < 0x9A) return;
    setCyclePhase(on ? int(cycleNow() / 50 % 10) : 0);
}

bool GameScreen::cycleStands() const {
    return finish_.active() || stage_.active() || victory_.active() || balance_.active() || overview_.isOpen();
}

void GameScreen::setCyclePhase(int phase) {
    if (!world_ || !world_->format->palette || world_->format->palette->ncolors < 0x9A) return;
    if (phase == cyclePhase_) return;
    cyclePhase_ = phase;
    SDL_Color colors[10];
    for (int i = 0; i < 10; ++i) colors[i] = cycleBase_[size_t((i - phase + 10) % 10)];
    SDL_SetPaletteColors(world_->format->palette, colors, 0x90, 10);
    std::array<DacColours::Rgb, DacColours::kWaterCount> water;
    for (size_t i = 0; i < water.size(); ++i) water[i] = DacColours::Rgb{colors[i].r, colors[i].g, colors[i].b};
    dac_.setWater(water); // the DAC write also recolours sprites and pictures
}

// seg5:3C79 (from seg6:2BD9 at every redraw of the map by seg2:05A8(1), the season
// change seg8:1694 and the reactivation seg4:0D06) or, with Colorcycle off, seg5:186A:
// the land colours for the month and the origin's latitude. Here at every frame from
// the drawn origin; the map's palette and, through dac_, the sprites and pictures.
void GameScreen::applySeasonGround(SDL_Point origin) {
    SDL_Palette* palette = world_ && world_->format ? world_->format->palette : nullptr;
    if (!palette || palette->ncolors < SeasonGround::kFirst + SeasonGround::kCount) return;
    const SeasonGround g = mapGround(game_.colorcycle(), game_.calendar().month, origin.y / WorldMap::kTile,
                                     viewSize().height);
    bool same = groundSet_;
    for (size_t i = 0; same && i < g.colours.size(); ++i)
        same = g.colours[i].r == ground_[i].r && g.colours[i].g == ground_[i].g && g.colours[i].b == ground_[i].b;
    if (same) return;
    ground_ = g.colours;
    groundSet_ = true;
    SDL_Color colours[SeasonGround::kCount];
    for (int i = 0; i < SeasonGround::kCount; ++i)
        colours[i] = SDL_Color{g.colours[size_t(i)].r, g.colours[size_t(i)].g, g.colours[size_t(i)].b, 255};
    SDL_SetPaletteColors(palette, colours, SeasonGround::kFirst, SeasonGround::kCount);
    std::array<DacColours::Rgb, DacColours::kGroundCount> ground;
    for (size_t i = 0; i < ground.size(); ++i) ground[i] = DacColours::Rgb{colours[i].r, colours[i].g, colours[i].b};
    dac_.setGround(ground);
}

// seg2:1CB0 for the current player DS:94E2: the stop on a field (seg2:2021 with
// DS:9AD0 != 0, DS:9592 != -1) computes the arrows (seg2:20FC -> 482C); the first pass
// of a turn counts as a stop (seg2:048A sets DS:9AD0 = 0xFF after hiding them at 0485);
// the departure from rest hides them (seg2:1F4F -> 4A7B). They are not recomputed while
// the vehicle keeps standing. The player is the one of the last turn start seg2:0407
// (turnPlayer: the hide at 0485 belongs to it), so a pending change message keeps them.
void GameScreen::updateRouteArrows() {
    const int p = turnPlayer();
    // In front of a barrier (DS:1A6A) the vehicle is on the road: seg2:482C runs only at a
    // stop on a field (seg2:2021 with DS:9592 != -1), and the departure hid them (1F4F).
    if (p < 0 || shownField_[size_t(p)] < 0 || vehicleMoving(p) || game_.stoppedAtBarrier()) {
        arrowsPlayer_ = -1;
        routeArrows_ = RouteArrows{};
        return;
    }
    const int field = game_.playerField(p);
    // The destination too: a network client's window built them for its own title game
    // before the host's state came (round mp-net-hotseat3: the arrows pointed elsewhere).
    if (p == arrowsPlayer_ && field == arrowsField_ && game_.turnSerial() == arrowsTurn_
        && game_.destination() == arrowsDestination_)
        return;
    arrowsDestination_ = game_.destination();
    arrowsPlayer_ = p;
    arrowsField_ = field;
    arrowsTurn_ = game_.turnSerial();
    routeArrows_ = routeArrows(board_, game_.distanceTable(), field);
}

void GameScreen::drawRouteArrows(const SDL_Rect& target, SDL_Point origin, int z) {
    updateRouteArrows();
    if (surroundings_) { // the slots hold Umfeld's edge arrows (seg6:3A14); 3DF9 recomputes the route
        drawSurroundingsArrows(target, origin, z);
        return;
    }
    const int p = arrowsPlayer_;
    if (p < 0 || !routeArrows_.any()) return;
    // The vehicle's sprite list entry is (+0x16, +0x18 - +0x2E); every entry is drawn
    // at (-16, -16) minus the origin (seg2:3EB0).
    const SDL_Point at = shown_[size_t(p)];
    const int height = air_[size_t(p)].height;
    for (int k = 0; k < 4; ++k) {
        if (!routeArrows_.shown[size_t(k)]) continue;
        SDL_Texture* arrow = sprite(routeArrowSprite(k, routeArrows_, surroundings_));
        if (!arrow) continue;
        int w = 0, h = 0;
        SDL_QueryTexture(arrow, nullptr, nullptr, &w, &h);
        const ArrowOffset d = routeArrowOffset(k);
        const SDL_Rect box{target.x + (at.x + d.x - origin.x - kSpriteShift) * z,
                           target.y + (at.y - height + d.y - origin.y - kSpriteShift) * z, w * z, h * z};
        SDL_RenderCopy(renderer_, arrow, nullptr, &box);
    }
}

void GameScreen::drawSurroundingsArrows(const SDL_Rect& target, SDL_Point origin, int z) {
    if (!surroundingsArrowsVisible(SDL_GetTicks() - surroundShownAt_)) return;
    // The slots' state 1 makes the sprite pass seg2:4AD8 enter PR0..PR3 (DS:1B2A, the
    // outward table while DS:169C != 0) at the slot position; seg6:3A14's own names
    // P_UP / P_RIGHT / P_DOWN / P_LEFT (DS:1795..17BF) are in no .sbs of the data.
    const SurroundingsArrows a = surroundingsArrows(TilePoint{surroundOrigin_.x, surroundOrigin_.y}, viewSize());
    static const char* const kNames[4] = {"PR0", "PR1", "PR2", "PR3"};
    for (int k = 0; k < 4; ++k) {
        if (!a.shown[k]) continue;
        SDL_Texture* arrow = sprite(kNames[k]);
        if (!arrow) continue;
        int w = 0, h = 0;
        SDL_QueryTexture(arrow, nullptr, nullptr, &w, &h);
        const SDL_Rect box{target.x + (a.x[k] - origin.x - kSpriteShift) * z,
                           target.y + (a.y[k] - origin.y - kSpriteShift) * z, w * z, h * z};
        SDL_RenderCopy(renderer_, arrow, nullptr, &box);
    }
}

void GameScreen::tickAmbient(bool views) {
    const Uint32 now = frameClock_ ? frameHostMs_ : SDL_GetTicks(); // network: the host's frame
    // seg8:83B4: without [Setup] Animations nothing moves (the tiles keep their state).
    if (!ambientMap_ || !world_ || settings_.value[Settings::Animations] == 0) { ambientLast_ = now; return; }
    if (frameClock_) ambientLast_ -= ambientLast_ % kVehicleTickMs; // passes on whole multiples
    int passes = int((now - ambientLast_) / kVehicleTickMs); // one per idle pass of seg2:1C37
    if (passes <= 0) return;
    // No long catch-up after a stall: only the last 10 passes are made. `first` is the clock
    // of the first pass made (a network game's list start, ambientOrigin: a host whose first
    // frame came long after its world was loaded made only these, round mp-net-parity2).
    const int made = std::min(passes, 10);
    const Uint32 first = ambientLast_ + Uint32(passes - made) * kVehicleTickMs;
    ambientLast_ += Uint32(passes) * kVehicleTickMs;
    passes = made;
    std::vector<AmbientCell> changed;
    std::vector<int> sounds;
    // seg2:05A8 -> seg8:7F7D after every change of the view: the list of animated objects
    // is rebuilt from the origin (tiles, shifted to pixels there) and the view's size (pixels).
    const SDL_Point origin = viewOrigin();
    const MapViewSize size = viewSize();
    const std::array<int, 4> view{origin.x / WorldMap::kTile, origin.y / WorldMap::kTile, size.width, size.height};
    if (view != ambientView_) {
        ambientView_ = view;
        ambientSince_ = first;
        startAmbientView(view, changed);
    }
    // RECOMP (network client): the host's window started this view's list from an earlier
    // pass than this window noticed it (its zoom came here a host frame later): the list is
    // started again from the host's pass and brought to this frame's first pass, without the
    // sounds of those passes (their time is gone). Bounded: older origins are left alone.
    // The objects' cells get back their tiles of this window's own start first (round
    // mp-net-parity10, P9d_D8: seg8:7FAB's last frames of this window's list stood on the
    // map, at the host only the tiles before it, until the object's first run).
    constexpr Uint32 kMaxAmbientCatchUp = 250; // passes, 5 s
    if (frameClock_ && hostAmbient_.x == view[0] && hostAmbient_.y == view[1] && hostAmbient_.sinceMs != ambientSince_
        && hostAmbient_.sinceMs <= first && (first - hostAmbient_.sinceMs) / kVehicleTickMs <= kMaxAmbientCatchUp) {
        ambientSince_ = hostAmbient_.sinceMs;
        ambientRng_.srand(ambientSeed(view));
        ambient_.restartView(view[0], view[1], view[2], view[3], *ambientMap_, ambientRng_, changed);
        std::vector<int> gone;
        for (Uint32 t = ambientSince_; t < first; t += kVehicleTickMs) ambient_.tick(*ambientMap_, ambientRng_, changed, gone);
    }
    for (int i = 0; i < passes; ++i) ambient_.tick(*ambientMap_, ambientRng_, changed, sounds);
    if (!changed.empty() && SDL_LockSurface(world_.get()) == 0) {
        auto* pixels = static_cast<uint8_t*>(world_->pixels);
        for (const AmbientCell& c : changed)
            renderCell(*ambientMap_, tiles_, views, c.x, c.y,
                       pixels + size_t(c.y) * WorldMap::kTile * size_t(world_->pitch) + size_t(c.x) * WorldMap::kTile,
                       world_->pitch);
        SDL_UnlockSurface(world_.get());
    }
    if (sound_) for (int s : sounds) sound_->play(6, s); // seg8:848C: channel 6
}

void GameScreen::startAmbientView(const std::array<int, 4>& view, std::vector<AmbientCell>& changed) {
    // RECOMP (network game): the original draws these numbers from the game's rand at a rate
    // that depends on waiting (ambient.hpp), the rebuild from a generator of its own; so that
    // every machine's window shows the same animations, it starts the objects of a new view
    // from a value of that view, at the host's pass (followAmbientOrigin).
    if (frameClock_) ambientRng_.srand(ambientSeed(view));
    ambient_.setView(view[0], view[1], view[2], view[3], *ambientMap_, ambientRng_, changed);
}

void GameScreen::drawMap() {
    // The map window clears its WinG bitmap (PATBLT BLACKNESS, seg6:171E) and draws
    // the world from the tile origin DS:956A/9568 into DS:94DA..94DE.
    drawWindowBorder(renderer_, [this](const std::string& name) { return sprite(name); }, toSdl(layout_.map),
                     BorderSize::Thin); // seg6:1763
    const SDL_Rect map = toSdl(layout_.mapClient());
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer_, &map);
    // [Setup] Colorcycle ("Wellen und Jahreszeiten", the game's rule input): off fixes the
    // tile directory DS:2CA to 1 (seg5:1929) and stops the water's palette cycle (seg5:3C22).
    const bool colorcycle = game_.colorcycle();
    const int season = game_.loadedSeason();
    updateSeasonWipe(wipeNow()); // the old tiles stay while the old map is blacked out
    if (season != worldSeason_ && seasonWipe_.stage(wipeNow()) != SeasonWipe::Stage::Out) {
        // seg5:186A -> seg6:027F (0297), seg5:3CB6 (3E1C), seg8:7CFB (7D14): the wait cursor.
        const WaitCursorScope wait;
        world_ = loadSeasonWorld(root_, season, settings_.value[Settings::Views] != 0, &tiles_); // Views
        // seg8:7CFB: the animated objects of the map (rebuilt with the season's tiles).
        try {
            ambientMap_ = std::make_unique<WorldMap>(readFile(findCaseInsensitive(root_, fs::path("map") / "europe.map")));
            ambient_.build(*ambientMap_);
            ambientView_ = {-1, -1, -1, -1}; // the list is built at the next pass
        } catch (const std::exception&) {
            ambientMap_.reset();
        }
        ambientLast_ = frameClock_ ? frameHostMs_ : SDL_GetTicks();
        worldSeason_ = season;
        if (world_ && world_->format->palette && world_->format->palette->ncolors >= 0x9A)
            for (int i = 0; i < 10; ++i) cycleBase_[size_t(i)] = world_->format->palette->colors[0x90 + i];
        cyclePhase_ = 0;
        groundSet_ = false; // the loaded palette holds the files' entries 0x33..0x38 again
        obstacleTiles_ = {}; // the fresh map has none of them yet
        eastShown_ = false;
    }
    if (!world_) return;
    syncObstacleTiles(settings_.value[Settings::Views] != 0);
    syncEastTiles(settings_.value[Settings::Views] != 0);
    // seg5:3C56(0) clears DS:13A4 while OUTLINE (seg1:A849), the ZIEL windows (seg7:267F,
    // 37A3), SIEG (seg7:73B4) and BILANZ (seg8:893C) exist: the cycle stands still and the
    // DAC keeps its last phase, which their pictures then show (record_canvas.hpp).
    if (cycleHeld_ && cycleHeldPhase_ >= 0) setCyclePhase(cycleHeldPhase_); // the host's (protocol 21)
    else if (!(cycleStands() || cycleHeld_)) cyclePalette(colorcycle);
    tickAmbient(settings_.value[Settings::Views] != 0);
    const SDL_Point origin = viewOrigin();
    applySeasonGround(origin);
    const int z = zoomFactor(); // the world area of the viewport is shown z times as large
    SDL_Rect source{origin.x, origin.y, layout_.viewport.w / z, layout_.viewport.h / z};
    const SDL_Rect target{map.x + layout_.viewport.x, map.y + layout_.viewport.y, source.w * z, source.h * z};
    // Only the visible area is converted from the indexed world, so a palette change
    // shows at once (the original changes the hardware palette, seg5:2FB4).
    if (!viewRgb_ || viewRgb_->w != source.w || viewRgb_->h != source.h) {
        viewRgb_.reset(SDL_CreateRGBSurfaceWithFormat(0, source.w, source.h, 32, SDL_PIXELFORMAT_ARGB8888));
        viewTexture_.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             source.w, source.h));
    }
    if (!viewRgb_ || !viewTexture_) return;
    SDL_BlitSurface(world_.get(), &source, viewRgb_.get(), nullptr);
    SDL_UpdateTexture(viewTexture_.get(), nullptr, viewRgb_->pixels, viewRgb_->pitch);
    SDL_RenderCopy(renderer_, viewTexture_.get(), nullptr, &target);
    if (ambientMap_) // the cells' foreground pass in the colours of this frame
        foreground_.build(renderer_, *ambientMap_, tiles_, settings_.value[Settings::Views] != 0,
                          *world_->format->palette, source);
    drawMapSprites(target, origin, z);
    if (nails_.isOpen() && !compassCaptured_) captureCompass(source, origin);
    if (!nails_.isOpen()) compassCaptured_ = false;
}

void GameScreen::draw() {
    if (sound_) {
        sound_->setEnabled(settings_.value[Settings::Wave] != 0);
        sound_->setMasterVolume(settings_.masterVolume);
        sound_->setEffectsVolume(settings_.effectsVolume);
        sound_->setVoiceVolume(settings_.voiceVolume);
        sound_->setVoiceEnabled(settings_.value[Settings::Voice] != 0); // DS:B5D4
    }
    if (intro_.active()) { // INTRO (seg7:0000, before the title) as a child of the canvas, which
        // already paints bk.bmp (created and shown at seg5:1C59 / 1C81, WM_PAINT seg8:01B7)
        if (SDL_Texture* background = art(fs::path("butt") / std::to_string(layout_.artDir) / "bk.bmp"))
            drawBackground(background);
        intro_.draw();
        subtitles_.draw();
        return;
    }
    if (!picture_.empty()) {
        if (SDL_Texture* t = art(fs::path("butt") / std::to_string(layout_.artDir) / picture_)) {
            const SDL_Rect stage = toSdl(layout_.stage());
            SDL_RenderCopy(renderer_, t, nullptr, &stage);
        }
        messages_.draw(game_); // the recomp's quit question on a desktop close
        return;
    }
    if (options_.isOpen()) { // OPTION covers the canvas
        {
            const StageViewport guard(renderer_, layout_);
            options_.draw();
        }
        messages_.draw(game_); // the recomp's quit question on a desktop close
        return;
    }
    if (title_ && setup_.isOpen()) { // PLAYER replaces the title (seg4:0DA9)
        {
            const StageViewport guard(renderer_, layout_);
            setup_.draw();
        }
        messages_.draw(game_); // the recomp's quit question on a desktop close
        return;
    }
    if (title_) {
        if (SDL_Texture* t = art(fs::path("butt") / std::to_string(layout_.artDir) / languageDir(language_) / "t.bmp")) {
            const SDL_Rect stage = toSdl(layout_.stage());
            SDL_RenderCopy(renderer_, t, nullptr, &stage);
        }
        if (stages_.isOpen()) { // TEMP after PLAYER (seg4:0E54), a child of the canvas
            stages_.draw();
            messages_.draw(game_); // the recomp's quit question on a desktop close
            return;
        }
        save_.draw(slots_);
        join_.draw(); // recomp: the join dialog (src/join_view.hpp)
        menu_.draw();
        messages_.draw(game_); // the quit question (seg4:0EDF) also opens over the title
        return;
    }
    // Canvas (seg8:0000): butt/<n>/bk.bmp fills the client area.
    if (SDL_Texture* background = art(fs::path("butt") / std::to_string(layout_.artDir) / "bk.bmp"))
        drawBackground(background);
    drawMap();
    { // seg8:0E20 mode 0 over the map window's client area (season change)
        const SDL_Rect map = toSdl(layout_.mapClient());
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        for (const BlindRun& run : seasonWipe_.blackRows(map.h, wipeNow())) {
            const SDL_Rect band{map.x, map.y + run.top, map.w, run.height};
            SDL_RenderFillRect(renderer_, &band);
        }
    }
    drawnShown_ = shownPlayer(), drawnTurn_ = turnPlayer();
    drawPortrait();
    drawHandStack();
    drawPlayerInfo();
    const Uint32 now = SDL_GetTicks();
    const Uint32 slotNow = presentationNow(); // the slot machine follows the tempo
    if (game_.spinSerial() != seenSpin_ // a new spin: the slot machine runs over the map after the card's film / message
        && slotWindowMayOpen({film_.active(), filmsQueued_, messages_.open(), game_.hasNotices()})) {
        seenSpin_ = game_.spinSerial();
        const int p = game_.currentPlayer();
        slot_.start(game_.lastReels(), slotNow,
                    p >= 0 && game_.isComputer(p) ? SlotTiming::Mode::Automatic
                    : p >= 0 && followSlots_[size_t(p & 7)] ? SlotTiming::Mode::Follow : SlotTiming::Mode::Keys);
        reelsPending_ = true; // the reels turn once the window has slid in
        slotOutSound_ = true;
    }
    updateSlotFollow(slotNow);
    if (reelsPending_ && slot_.running(slotNow)) {
        reelsPending_ = false;
        if (sound_) sound_->play(3, 5, 0xFFFF); // Walze10 endless while the reels turn (seg2:78B1)
        reelsSounding_ = true;
    }
    if (reelsSounding_ && slot_.stopped(slotNow)) { // count-up: Zaehler1 (seg2:7C83), channel 3 flushed (7E74)
        reelsSounding_ = false;
        if (sound_) {
            sound_->stop(3);
            sound_->play(4, 6);
        }
    }
    // seg2:6B08: the key after the count plays seg1:2C9B(1, 2, 0) — sound 2 on channel 1,
    // as the lever (6A97) and the stop key (6AF7) — before the slide-out (67B8); a
    // computer's key posted after its hold (seg2:664E) takes the same path.
    if (slotOutSound_ && slot_.timing().released(slotNow)) {
        slotOutSound_ = false;
        if (sound_) sound_->play(1, 2);
    }
    slot_.draw(layout_.mapClient(), slotNow); // a child of the map window: client coordinates
    if (estates_.isOpen()) {
        std::array<char, 8> letters{};
        for (size_t i = 0; i < 8; ++i) letters[i] = kPortraitLetters[i]; // seg2:2D43
        estates_.draw(estateRows(), letters);
    }
    // seg7:674D: the window follows the one-reel spin: seg2:6426 returns only when its window
    // has closed (the loop seg2:65C4..667D runs until DS:A780 = 0), then seg7:680B creates
    // the Risiko window. Nothing of it shows before or over the slot window.
    if (risikoWindowShown(game_.phase() == Game::Phase::Risiko, game_.spinSerial() == seenSpin_, slot_.active(slotNow))
        || risiko_.blinking(now))
        risiko_.draw(game_.risiko().shownLight, game_.risiko().shownButton, now); // the last repaint
    else if (const Notice* n = messages_.open() ? messages_.front() : nullptr; n && n->text >= 41001 && n->text <= 41003)
        risiko_.drawResult(now); // seg7:69DE / 6AE3 / 6B52: the window stays behind its result text
    overview_.draw(game_, dragoVehicle_.placed() ? SDL_Point{dragoVehicle_.x(), dragoVehicle_.y()}
                                                 : SDL_Point{-1, -1});
    finish_.draw(SDL_GetTicks());
    victory_.draw(SDL_GetTicks());
    balance_.draw(SDL_GetTicks());
    stage_.draw(SDL_GetTicks());
    if (victory_.active() || balance_.active() || stage_.active()) subtitles_.draw(); // updateSubtitles
    cardShop_.draw(game_);
    cards_.draw(sprite(std::string("dis_") + language_)); // "dis_%c" with the language letter DS:A0F0 (seg1:190D)
    selectPlayer_.draw();
    flight_.draw();
    if (nails_.isOpen()) nails_.draw(compassCaptured_ ? compass_.get() : nullptr);
    invest_.draw();
    stat_.draw();
    save_.draw(slots_);
    // M1 when DS:9D40 = DS:A778 (seg4:12FC): the move is complete, its Return accepts the field.
    mouseControl_.draw(game_.moveComplete() || game_.phase() == Game::Phase::Arrived);
    film_.draw();
    sight_.draw();
    menu_.draw();
    if (!eventSceneActive(sceneNow())) messages_.draw(game_); // seg8:6EF2 after the animation
}

void GameScreen::drawBackground(SDL_Texture* background) {
    drawCanvasBackground(renderer_, background, layout_); // shared with the loading logo
}

std::vector<EstateRow> GameScreen::estateRows() const { return estateRows(game_); }

std::vector<EstateRow> GameScreen::estateRows(const TableState& game) const {
    if (!estates_.isOpen()) return {};
    if (estates_.statistics())
        return statisticsRows(game, estates_.player(), estates_.category(), estates_.sort(), !estates_.forced());
    return dtvr::estateRows(game, estates_.town(), estates_.tab());
}

} // namespace dtvr
