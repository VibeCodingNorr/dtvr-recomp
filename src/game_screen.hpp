// SPDX-License-Identifier: GPL-3.0-only
// The game window as in rally.exe (round 21): canvas with the desk background,
// the map window, the driver portrait and the player info panel. All art is
// loaded at run time from the user's installation (docs/formats.md "Game window").
#pragma once

#include "dac_texture.hpp"
#include "layout.hpp"
#include "input_anchor.hpp"
#include "map_scroll.hpp"
#include "event_scenes.hpp"
#include "mouse_control_view.hpp"
#include "film_view.hpp"
#include "vehicle_air.hpp"
#include "vehicle_anim.hpp"
#include "vehicle_legs.hpp"
#include "carry_flight.hpp"
#include "panel.hpp"
#include "drago_rewind.hpp"
#include "drago_vehicle.hpp"
#include "presentation_clock.hpp"
#include "sight_view.hpp"
#include "play_view.hpp"
#include "sdl_assets.hpp"
#include "season_wipe.hpp"
#include "season_palette.hpp"
#include "shot_digest.hpp"
#include "route_arrows.hpp"
#include "map_foreground.hpp"
#include "card_view.hpp"
#include "card_shop_view.hpp"
#include "select_player_view.hpp"
#include "flight_view.hpp"
#include "nails_view.hpp"
#include "invest_view.hpp"
#include "risiko_view.hpp"
#include "estates_view.hpp"
#include "finish_view.hpp"
#include "victory_view.hpp"
#include "balance_view.hpp"
#include "stage_view.hpp"
#include "subtitle_view.hpp"
#include "intro_view.hpp"
#include "ambient.hpp"
#include "join_view.hpp"
#include "save_view.hpp"
#include "stat_view.hpp"
#include "options_view.hpp"
#include "overview_view.hpp"
#include "setup_view.hpp"
#include "stages_view.hpp"
#include "window_border.hpp"
#include "menu_view.hpp"
#include "message_view.hpp"
#include "slot_view.hpp"
#include "sound.hpp"
#include "text.hpp"

#include <climits>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace dtvr {

class GameScreen {
public:
    GameScreen(SDL_Renderer* renderer, const std::filesystem::path& root, const ScreenLayout& layout,
               const Board& board, const std::vector<Town>& towns, const Game& game,
               std::map<int, std::string> texts, char language);
    void draw();
    // Title (seg8:03AB): window TITEL over the canvas with butt/<n>/<lang>/t.bmp
    // (DS:17FB); the menu MAIN is drawn above it.
    void setTitle(bool title) { title_ = title; }
    // Credits (1026 -> seg6:0A4D(.., "Credits.bmp", 1)): the picture butt/<n>/Credits.bmp
    // in a modal window PICT over the canvas (English: butt/<n>/<letter>/credits.bmp,
    // see creditsPicture in edition.hpp).
    void showPicture(const std::string& file) { picture_ = file; }
    char languageLetter() const { return language_; } // DS:A0F0 as stored
    bool pictureShown() const { return !picture_.empty(); }
    void closePicture() { picture_.clear(); }
    bool title() const { return title_; }
    // The vehicle sets of the drivers in play (after loading a game).
    void loadDriverSprites();
    void ensureDriverSprites(); // the vehicle sets of the slots in play, loaded once each
    // A new or loaded game starts from a freshly read map/europe.map (user decision
    // 2026-11-26, both editions): the US retail rally.exe reloads it there (R seg5:182F
    // from seg5:186A(.., 1) and the loader R seg8:AF67), the German one reads it once per
    // run (D seg5:1559), so tiles changed by the previous game would stay. The next
    // drawMap rebuilds the world bitmap and the ambient animations' map from the file.
    void reloadMap() {
        worldSeason_ = -1;
        seasonWipe_.stop();
        seasonChangesSeen_ = game_.seasonChanges();
    }
    MessageView& messages() { return messages_; }
    // RECOMP (round mp-net-parity13, owner_windows.hpp ownQuestionApart): this machine's own quit
    // question in a network game, apart from the shared message queue and drawn over everything.
    MessageView& ownQuestion() { return ownQuestion_; }
    void drawOwnQuestion() { ownQuestion_.draw(game_); }
    MenuView& menu() { return menu_; }
    MouseControlView& mouseControl() { return mouseControl_; }
    FilmView& film() { return film_; }
    SightView& sight() { return sight_; }
    // The SUBTITLE window of the running announcement, year balance or victory: polled in the
    // frame's logic (their loops poll seg1:41EF every pass), closed with them (seg6:6554).
    // RECOMP (protocol 20): the text shown for the clients, and a client's window following it.
    void updateSubtitles(Uint32 now);
    uint16_t subtitleShown() const { return subtitles_.shown(); }
    void setSubtitlesFollowing(bool following) { subtitles_.setFollowing(following); }
    void followSubtitle(uint16_t text) { subtitles_.followHost(text); }
    // seg2:1DE2: with [Setup] Views the human's vehicle stops at a view point cell
    // while no direction key is held (DS:A77A = 0); a held key drives on.
    void setArrowHeld(bool held) { arrowHeld_ = held; }
    // RECOMP (network game): the view points this window's player drove on from (its key's
    // timing), for the other machines, and the ones a followed player's window did.
    // `since`: the presentation time the drive-on frame counted its passes from (protocol 23).
    struct ViewPass { int turn = 0, x = 0, y = 0; Uint32 since = 0; };
    std::vector<ViewPass> takeViewPasses() { std::vector<ViewPass> v; v.swap(viewPasses_); return v; }
    void followViewPass(const ViewPass& pass) { followedPasses_.push_back(pass); }
    bool viewStopped() const { return viewStop_; }
    SDL_Point viewStopCell() const { return viewCell_; }
    const std::filesystem::path& root() const { return root_; }
    const ScreenLayout& layout() const { return layout_; }
    CardView& cards() { return cards_; }
    CardShopView& cardShop() { return cardShop_; }
    SelectPlayerView& selectPlayer() { return selectPlayer_; }
    FlightView& flight() { return flight_; }
    NailsView& nails() { return nails_; }
    InvestView& invest() { return invest_; }
    RisikoView& risiko() { return risiko_; }
    EstatesView& estates() { return estates_; }
    SaveView& saveDialog() { return save_; }
    JoinView& joinDialog() { return join_; } // recomp: the join dialog in the save dialog's scheme
    StatView& statement() { return stat_; } // STAT (seg1:972F)
    SetupView& setup() { return setup_; }
    StagesView& stages() { return stages_; }
    OverviewView& overview() { return overview_; }
    FinishView& finish() { return finish_; }
    VictoryView& victory() { return victory_; }
    BalanceView& balance() { return balance_; }
    StageView& announcement() { return stage_; }
    // `seed`: the light's generator (StageView::LightRule), 0 for this window's own.
    bool startAnnouncement(int mode, int variant, Uint32 now, uint32_t seed = 0, bool followHost = false);
    bool startBalance(Uint32 now, BalanceView::Commands commands = {}, bool followHost = false);
    bool startVictory(Uint32 now, bool followHost = false); // RECOMP: followHost for a network client
    // seg5:0174 -> seg7:0000 before the title with [Setup] ShowIntro.
    bool startIntro(MsRandom& random, Uint32 now); // `random`: the session's generator
    IntroView& intro() { return intro_; }
    // Starts the finish sequence for a destination field and driver.
    bool startFinish(int field, int player, Uint32 now, bool followHost = false);
    OptionsView& options() { return options_; }
    const Settings& settings() const { return settings_; }
    TextRenderer& textRenderer() { return text_; }
    // Stores the options (seg1:ACE7 star) and applies them (Views: tile 0x33 on the map).
    void applySettings(const Settings& settings);
    // Sounds (round 40): the screen plays the slot machine's; may be null.
    void setSound(SoundPlayer* sound) { sound_ = sound; }
    const SaveSlots& saveSlots() const { return slots_; }
    const std::map<int, std::string>& texts() const { return texts_; }
    std::vector<EstateRow> estateRows() const;
    std::vector<EstateRow> estateRows(const TableState& game) const; // the open dialog's rows of `game`
    // Top-left world pixel shown in the viewport (follows the current player).
    SDL_Point viewOrigin() const;
    // Animation tempo (recomp, [Extensions] AnimationTempo): the presentation time of
    // event animations and the vehicles' drive; call once per frame with real time.
    // `paused` (the recomp menu) stops it.
    void tickPresentation(Uint32 realNow, bool paused);
    Uint32 presentationNow() const { return clock_.now(); }
    // Event animations (Nessie, Erdbeben ...) and the vehicles' frames: AnimationTempo
    // only, so a computer's turn under Computerzüge shows them at full length.
    Uint32 sceneNow() const { return animClock_.now(); }
    // The shared layout changed size (widescreen switch): keep the map origin valid.
    void layoutChanged();
    // Smooth driving (round 31): the drawn vehicle runs after the game position at
    // 4 pixels per 20 ms tick (seg2:1CB0: DS:19EA / 19F4 = 2, shifted by DS:34 = 1).
    // `now` is presentation time.
    void advanceVehicles(Uint32 now);
    // RECOMP (network game): every vehicle is put where the game has it at the next
    // advance (a client catching up with the host's state, game_window_share.cpp).
    void snapVehicles() { shownField_.fill(-1); for (VehicleLegs& l : legs_) l.clear(); }
    // RECOMP, a network client (round mp-net-parity9): the fields of the states this frame
    // took and when the host's drive started from each (NetClientSession::takeFieldMarks).
    // Host frames taken at once still start every step on the pass the host's did.
    void followFieldMarks(std::vector<FieldMark> marks) { fieldMarks_ = std::move(marks); }
    // seg2:3216: centre the map on the current player (Space, zoom, turn start, spin).
    void centreOnPlayer();
    // The players of a message of the player change while it is open or waiting, else
    // the current player: turnPlayer() of the last turn start seg2:0407 (hand stack
    // 047D, centring 044E; Notice::started), shownPlayer() DS:94E2, whom the portrait
    // seg2:2E38, the name plate 3708 and PLINFO seg5:607B show (Notice::candidate; seg8:1624
    // redraws them at 16CB-16D7 before an event's message).
    int turnPlayer() const;
    int shownPlayer() const;
    // Slots whose human player sits at another machine (recomp, stage B4b): their slot
    // machine follows his window's events (SlotTiming::Mode::Follow, followSlot()); the
    // keys are pressed there. A computer's runs by itself everywhere (seg2:664E).
    void setFollowSlots(const std::array<bool, kPlayerSlots>& slots) { followSlots_ = slots; }
    // RECOMP: the slot window of the current spin for the other machines: this window's
    // own events when its player plays it here, else the ones it follows.
    SlotShow slotShow() const;
    bool slotPlayedHere() const { return slot_.timing().mode() == SlotTiming::Mode::Keys; }
    // RECOMP: the events of the player's window (taken for the spin they name).
    void followSlot(const SlotShow& show);
    // RECOMP (protocol 11): the map view (origin, the current player's zoom) of the host's
    // window, which a client's window takes (the one screen's view).
    struct MapView { int x = 0, y = 0; bool zoom = false; };
    MapView mapView() const;
    void followView(const MapView& view);
    // RECOMP (protocol 13): this window's canvas and map geometry for a point of the input
    // owner (input_anchor.hpp); the window that takes it is GameWindow's (inputWindow).
    AnchorFrame anchorFrame() const;
    // The field a player's vehicle is drawn on (protocol 11: the input's presentation point).
    int shownField(int player) const { return player >= 0 && player < kPlayerSlots ? shownField_[size_t(player)] : -1; }
    // RECOMP (protocol 11): the water cycle runs on the host window's clock (`offset` ms
    // added to this window's).
    void setCycleClock(uint32_t offset) { cycleOffset_ = offset; }
    // RECOMP (round mp-net-parity4): a client's water cycle also stands while the host's
    // window runs a show (ShowState): the host's show starts in its frame logic, before that
    // frame's draw, a client's one host frame later (it learns of it with the frame's input
    // part), so its cycle would have stepped once more and kept another phase. Round
    // mp-net-parity5 (protocol 21): it stands at the host's phase `phase` (-1: its own), also
    // for OUTLINE, and however late or early the client's own window opens or starts the show.
    void holdCycle(bool held, int phase = -1) {
        cycleHeld_ = held;
        cycleHeldPhase_ = held ? phase : -1;
    }
    // seg5:3C56(0): this window's water cycle stands (OUTLINE, the ZIEL windows, SIEG, BILANZ),
    // at the phase cyclePhase().
    bool cycleStands() const;
    int cyclePhase() const { return cyclePhase_; }
    // RECOMP (protocol 12, a network game): every window's presentation runs on the host
    // window's frames. The host's and each client's window count the vehicles' and the
    // ambient animations' 20 ms passes on whole multiples of the presentation clocks (not
    // from their own first frame), and the water cycle on the frame's host clock; a client
    // takes the host frame's clocks (followFrame) instead of its own.
    void setFrameClock(bool network) {
        frameClock_ = network;
        hostAmbient_ = AmbientOrigin{};
        hostAnims_.reset();
        hostDrago_.reset();
        hostLabelTurn_.reset();
        fieldMarks_.clear();
        if (!network) return;
        anim_.fill(VehicleAnimation{}); // the first animations from pass 0 (game_screen_map.cpp)
        worldSeason_ = -1; // the world and its ambient animations afresh, as at every machine
    }
    void followFrame(uint32_t hostMs, uint32_t presentationMs, uint32_t sceneMs, uint32_t realMs);
    // RECOMP (a network client, round mp-net-parity3): the host's game has replaced this window's
    // own default game (the first mirror). The host's vehicles started their animations from
    // pass 0 of its clock (setFrameClock); this window's had started with the default game's
    // facings, so a vehicle whose facing the host's game changes would select its animation at
    // the mirror's pass and run a frame phase of its own. They start again from pass 0.
    void restartVehicleAnimations() { anim_.fill(VehicleAnimation{}); }
    // RECOMP (protocol 19): the vehicles' animations as this window drew them last; a client
    // takes the host's of a vehicle whose key it has selected as well (drawMapSprites): its
    // own select came at another pass when the drive's step started or ended at another
    // host frame than the host's (an owner's own keys come before the host's replay).
    std::array<VehicleAnimState, kPlayerSlots> vehicleAnimations() const;
    void followVehicleAnimations(const std::array<VehicleAnimState, kPlayerSlots>& host) { hostAnims_ = host; }
    // RECOMP (protocol 22, round mp-net-parity6): Dr. Drago's frames as of the animation pass at
    // which this window's records last changed (animateDrago); a client running the same records
    // takes the host's and steps them on to its own pass: its first pass and its record changes
    // came at other host frames, so its frames ran in another phase.
    DragoAnimState dragoAnimation() const { return dragoAnchor_; }
    void followDragoAnimation(const DragoAnimState& host);
    // RECOMP (protocol 22): the turn whose start (seg2:0407 / 048A) set the panel's field label
    // last; a client sets its label for a turn only once the host's window has.
    int labelTurn() const { return labelTurn_; }
    void followLabelTurn(int hostTurn);
    void setFrameHostMs(uint32_t hostMs) { frameHostMs_ = hostMs; } // the host's own frames
    // RECOMP (protocol 15): the ambient animations' list of the current view (tile origin) and
    // the host clock of the pass it was started from (tickAmbient). A client whose window
    // noticed the same view in another host frame starts its list from the host's pass again
    // (followAmbientOrigin), so its animations run in the host's phase.
    struct AmbientOrigin { int x = -1, y = -1; uint32_t sinceMs = 0; };
    AmbientOrigin ambientOrigin() const { return {ambientView_[0], ambientView_[1], ambientSince_}; }
    void followAmbientOrigin(const AmbientOrigin& host) { hostAmbient_ = host; }
    // Developer option --net-trace: a line on stderr whenever a vehicle starts a step.
    void setTrace(bool trace) { trace_ = trace; }
    // Developer aid (--shot-every, recomp): the presentation's moving quantities of the frame
    // drawn last, one `key=value` per line, written beside each numbered screenshot so that a
    // difference between two machines' pictures can be told from sampling (docs/architecture.md
    // "Measuring a network game against hotseat").
    std::string presentationStamp() const;
    // Notices from `limit` on wait for the finish or the announcement (stop_order.hpp
    // noticeLimit): rally.exe calls nextPlayer only after them (seg2:1486 / 146D before
    // seg2:161D), so a queued change message must not show its player earlier.
    void setNoticeLimit(int limit) { noticeLimit_ = limit; }
    // Event places (seg8 handlers): zoom in (seg6:2E54(2)), centre on the cell and
    // restore zoom and origin afterwards (seg8:1E17 ff.). `focus` < 0 ends it.
    void eventFocus(int cellX, int cellY);
    // Plays an event animation at a map cell (seg8:6E0F); the message waits for it.
    void startEventScene(const EventScene& scene, int cellX, int cellY, int corner, Uint32 now);
    bool eventSceneActive(Uint32 now) const;
    Uint32 eventSceneStart() const { return sceneStart_; } // the scene clock at its start
    // RECOMP (protocol 29): a network client's scene counts its passes from the host's start;
    // never later than this window's scene clock (an unsigned wrap would end it).
    void alignEventScene(Uint32 start) {
        if (scene_ && start <= animClock_.now()) sceneStart_ = start;
    }
    // The blind wipe of a season change (seg8:1624 -> seg8:0E20 mode 0) runs; it keeps
    // the game waiting like the synchronous original (src/season_wipe.hpp). Starts it
    // when the game has changed the season since the last call.
    bool seasonWipeActive() {
        updateSeasonWipe(wipeNow()); // the clock it runs on (network: the host frame's)
        return seasonWipe_.active(wipeNow());
    }
    // The slot machine is on the map (sliding in, turning, or sliding out; modal in rally.exe).
    bool slotActive(Uint32 now) const { return slot_.active(now); }
    // The lever's callback seg2:7671 has set the reels turning (the host's view of a remote
    // CancelRoll, stage A3b; the same test as slotCancel's reelsDrawn).
    bool slotReelsDrawn(Uint32 now) const { return slot_.running(now); }
    // The slot window of spin `serial` has been shown and has closed again.
    bool slotDone(int serial, Uint32 now) const { return seenSpin_ == serial && !slot_.active(now); }
    // Recomp (protocol 32): a rejoined window counts the game's last spin as shown (the host's
    // slot window had closed before he was back).
    void adoptSpin() { seenSpin_ = game_.spinSerial(); }
    // Films the window has taken from the game but not started yet (slotWindowMayOpen).
    void setFilmsQueued(bool queued) { filmsQueued_ = queued; }
    // Enter / Space in the slot window; the lever pull and the stop of the turning reels
    // play sound 2 on channel 1 (seg2:6A97, seg2:6AF7).
    bool slotKey(Uint32 now) {
        const int r = slot_.key(now);
        if ((r == 1 || r == 3) && sound_) sound_->play(1, 2); // the slide-out's: draw() (slotOutSound_)
        return r != 0;
    }
    // seg2:69AD for a human's Würfeln: the window closes at once with sound 7 on channel
    // 1 and the reels' sound on channel 3 stops. Returns false when not possible; else
    // `reelsDrawn` tells whether the lever had already set the reels turning.
    bool slotCancel(Uint32 now, bool& reelsDrawn) {
        if (!slot_.cancellable(now)) return false;
        reelsDrawn = slot_.running(now);
        slot_.timing().cancel(now); // closes it; reported to the other machines (recomp)
        reelsPending_ = reelsSounding_ = false;
        if (sound_) {
            sound_->play(1, 7);
            sound_->stop(3);
        }
        return true;
    }
    bool vehicleMoving(int player) const;
    SDL_Point vehicleTarget(int player) const; // its field, or the road cell before a barrier
    // DS:9CFE: Dr. Drago travels (form change, Hau ab); rally.exe waits (seg2:B454 / B55E).
    // DS:9CFE, and a travel the window has still to start (a form change after a Hau ab).
    // While the stage announcement is due or shown, a new placement of Dr. Drago waits.
    void holdDragoPlacement(bool hold) { dragoPlacementHold_ = hold; }
    // The travel still to come or running: Hau ab, or a form change.
    bool dragoHandOverDue() const {
        return dragoVehicle_.handingOver() || (dragoVehicle_.placed() && game_.dragoHandOvers() != dragoHandOversSeen_);
    }
    bool dragoFormChangeDue() const {
        return (dragoVehicle_.travelling() && !dragoVehicle_.handingOver())
               || (dragoVehicle_.placed() && game_.dragoFormChanges() != dragoFormChangesSeen_);
    }
    // seg3:28ED: the balloon of Tschüss / Flugzeug flies (DS:96A0 = 0: input and the game
    // wait), also while a flight of the game has not started yet.
    bool carrying() const { return balloon_.active() || game_.carryEvent().serial != balloonSeen_; }
    bool dragoTravelling() const {
        return dragoVehicle_.travelling()
               || (dragoVehicle_.placed() && (game_.dragoFormChanges() != dragoFormChangesSeen_
                                              || game_.dragoHandOvers() != dragoHandOversSeen_));
    }
    // Umfeld (seg6:3C94, round 37): the view leaves the player; a left click in a
    // 60-pixel edge strip (seg6:1798) or an arrow key moves it by a third of the view;
    // the right button (seg6:176E), Enter, Escape or Space end it. While it is open it
    // takes every key and mouse event (focus and capture). Returns true when it did.
    void startSurroundings();
    // Zoom (seg6:2E54(3), round 38): DS:9C70 toggles between 0 and 1 and is kept per
    // player (player +0x15); at 1 the viewport shows half the world area, twice as large.
    void toggleZoom();
    void setZoom(int player, bool zoom) { if (player >= 0 && player < kPlayerSlots) zoom_[size_t(player)] = zoom; }
    int zoomFactor() const;
    bool surroundings() const { return surroundings_; }
    bool handleSurroundings(const SDL_Event& event);
    // The SBS frames by name for views outside the screen (the recomp on-screen keyboard).
    SpriteLookup spriteLookup() { return [this](const std::string& name) { return sprite(name); }; }

private:
    void updateTurnLabel(bool wiping, bool standingOnly); // the panel label at a turn start (seg2:048A / 5AA8)
    void adoptHostDrago(uint32_t pass); // a client: the host's anchor of Dr. Drago's frames
    static constexpr char kPortraitLetters[8] = {'D', 'F', 'E', 'M', 'U', 'J', 'I', 'V'}; // seg2:2D43
    // seg2:1C87-1C90 synchronizes the driving loop with seg6:0CDF(20), independently
    // of the 50 ms palette timer. Vehicle definitions have delay 4; seg2:1941-1971
    // advances only when the old countdown is negative (src/vehicle_anim.hpp).
    static constexpr Uint32 kVehicleTickMs = 20;
    static constexpr int kMaxMissedPasses = 250; // 5 s of passes: a pass of a long-gone frame is not driven
    static constexpr int kSpriteShift = 16; // seg2:3F21 ff.: sprites drawn at (-16, -16)
    static constexpr const char* kDragoFiles[3] = {"f_bike.sbs", "f_car.sbs", "f_blimp.sbs"};
    SDL_Texture* art(const std::filesystem::path& relative); // cached, nullptr if missing
    SDL_Texture* sprite(const std::string& name);            // SBS frame by name (any loaded file)
    // seg3:2517: the 0x60 x 0x60 pixels of the map DIB from (player - 0x28) for the Nägel
    // compass, taken once when the window opens (src/game_screen_map.cpp).
    void captureCompass(const SDL_Rect& source, SDL_Point origin);
    Texture compass_{nullptr, SDL_DestroyTexture};
    bool compassCaptured_ = false;
    // [Setup] Animations: the ambient map animations (seg8:83A0 from seg2:1C37), on a
    // copy of the map with their own random numbers; cells are redrawn into world_.
    void tickAmbient(bool views);
    // The obstacle tiles written into the map (seg6:273B at seg8:48E9 / 59FB / 5E6F,
    // seg3:2172) and the cell values they replaced (+0xC, restored at seg8:6358).
    struct ShownObstacle { bool active = false; int x = 0, y = 0, layer = 0; uint16_t tile = 0, saved = 0; };
    std::array<ShownObstacle, ObstacleTable::kSlots> obstacleTiles_{};
    void syncObstacleTiles(bool views);
    // The open East's border tiles (seg8:69F0) are in the window's map.
    bool eastShown_ = false;
    void syncEastTiles(bool views);
    void redrawCell(int x, int y, bool views); // seg6:2C0A's three passes into the world DIB
    std::vector<Tile> tiles_;
    std::unique_ptr<WorldMap> ambientMap_;
    AmbientAnimations ambient_;
    MsRandom ambientRng_{1};
    Uint32 ambientLast_ = 0;
    std::array<int, 4> ambientView_{-1, -1, -1, -1}; // origin (tiles) and size of the listed view
    Uint32 ambientSince_ = 0;    // network: the host clock of the pass the list started from
    AmbientOrigin hostAmbient_;  // a client: the host window's (followAmbientOrigin)
    void startAmbientView(const std::array<int, 4>& view, std::vector<AmbientCell>& changed);
    static uint16_t ambientSeed(const std::array<int, 4>& view) {
        return uint16_t(view[0] * 251 + view[1] * 31 + view[2] * 7 + view[3]);
    }
    using SpriteSet = std::map<std::string, DacTexture>; // they follow the DAC writes (dac_colours.hpp)
    // `transparent`: the colour key (0 for SBS frames; seg2:9497 callers pass their own).
    void loadSprites(const std::filesystem::path& relative, SpriteSet& into, int transparent = 0);
    void loadSprites(const std::filesystem::path& relative) { loadSprites(relative, sprites_); }
    SDL_Texture* find(SpriteSet& set, const std::string& name);
    void drawMap();
    // The sprites of the map DIB over the world: vehicles, Dr. Drago, route arrows and the
    // event record, `target` being the view's world area at (origin) scaled by z.
    void drawMapSprites(const SDL_Rect& target, SDL_Point origin, int z);
    void drawPortrait();
    void drawHandStack(); // seg3:0EE8: the hand under the portrait while the card window is closed
    SDL_Rect portraitWindow_{}; // the PORTRAIT window of the last drawPortrait
    void drawPlayerInfo();
    // PLINFO paints only when seg5:607B invalidates it; nothing inside the balloon's
    // handler seg3:28ED or Flugzeug's seg3:3277-3361 does, so the panel keeps what it
    // showed before the card while the balloon flies (game_screen_panel.cpp).
    PlayerInfo panelShown_;
    PanelDistance panelDistance_; // the field of slot 3 (+0x3E, repainted as rally.exe does)
    bool estatesSeen_ = false;    // the town dialog was open in the last panel paint
    std::array<bool, kPlayerSlots> driverSetTried_{}; // ensureDriverSprites: loaded or reported
    bool panelPainted_ = false; // panelShown_ belongs to this game (reset by loadDriverSprites)
    void drawBackground(SDL_Texture* background); // butt/<n>/bk.bmp, stretched between its edges when wide

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C), for language paths
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    const Board& board_;
    const std::vector<Town>& towns_;
    const Game& game_;
    std::map<int, std::string> texts_;   // language file, UTF-8
    TextRenderer text_;
    std::array<bool, kPlayerSlots> followSlots_{};
    SlotShow followed_;      // the last events of a remote player's slot window (recomp)
    bool slotOutSound_ = false; // seg2:6B08's sound 2 is still due for this spin
    void updateSlotFollow(Uint32 now); // applies them to a following slot window
    SpriteSet sprites_;
    SpriteSet buySprites_;   // sbs/buy.sbs of the town dialog (seg1:4C45)
    std::array<SpriteSet, 3> dragoSprites_; // F_BIKE / F_CAR / F_BLIMP.sbs by form (seg2:9BAE, DS:3DB6 ff.)
    ForegroundLayer foreground_; // seg6:27E0(rect, 1) after each sprite with flag +0x18
    SpriteSet buyKeyed_;     // the same with colour key 0xFF: PFEIL1 / PFEIL2 (seg1:7540)
    SpriteSet lsSprites_;    // sbs/ls.sbs of the save dialog (seg8:B1CE)
    SpriteSet art_;
    DacColours dac_; // the water cycle and season land entries as written for the map
    Surface world_{nullptr, SDL_FreeSurface};      // 8-bit world, its palette cycles
    int worldSeason_ = -1;
    SeasonWipe seasonWipe_;    // real time: the original wipe has no timer
    int seasonChangesSeen_ = 0; // Game::seasonChanges() already wiped
    // The players the panel showed on the last frame, and while a season wipe runs the
    // ones it showed when it started: seg8:1624's wipe (1667-16AA) repaints only the map
    // window; the portrait, name plate, PLINFO and hand stack keep the previous player
    // until the turn start seg2:0407 after it (2D8D / 3708 / 607B / 0EE8).
    int drawnShown_ = -1, drawnTurn_ = -1, wipeShown_ = -1, wipeTurn_ = -1;
    void updateSeasonWipe(Uint32 realNow);
    std::array<SDL_Color, 10> cycleBase_{};        // palette entries 0x90..0x99 as loaded
    int cyclePhase_ = 0;
    uint32_t cycleOffset_ = 0; // setCycleClock
    bool cycleHeld_ = false;   // holdCycle
    int cycleHeldPhase_ = -1;
    bool frameClock_ = false;  // setFrameClock
    std::optional<std::array<VehicleAnimState, kPlayerSlots>> hostAnims_; // followVehicleAnimations
    bool trace_ = false;       // setTrace
    uint32_t frameHostMs_ = 0; // the host window's clock of the frame shown (frameClock_)
    uint32_t cycleNow() const { return frameClock_ ? frameHostMs_ : SDL_GetTicks() + cycleOffset_; }
    // The season wipe's clock (seg8:0E20 mode 0, recomp pass timing: season_wipe.hpp): a network
    // game's windows run it on the host frame's clock like the water cycle and the ambient
    // animations (round mp-net-parity13, tester audit 5: on its own clock a third machine drew
    // it one strip apart), a hotseat window on its own.
    uint32_t wipeNow() const { return frameClock_ ? frameHostMs_ : SDL_GetTicks(); }
    Surface viewRgb_{nullptr, SDL_FreeSurface};    // the visible world area, converted
    Texture viewTexture_{nullptr, SDL_DestroyTexture};
    void cyclePalette(bool on);
    void setCyclePhase(int phase); // the DAC entries 0x90..0x99 at `phase` (0..9)
    // seg5:3CB6: the six season colours 0x33..0x38 of the land, last written.
    std::array<SeasonRgb, SeasonGround::kCount> ground_{};
    bool groundSet_ = false;
    void applySeasonGround(SDL_Point origin);
    SlotView slot_;
    MessageView messages_;
    MessageView ownQuestion_;
    MenuView menu_;
    MouseControlView mouseControl_;
    FilmView film_;
    SightView sight_;
    bool arrowHeld_ = false, viewStop_ = false;
    std::vector<ViewPass> viewPasses_, followedPasses_;
    const ViewPass* ownerPassed(SDL_Point cell) const {
        for (const ViewPass& v : followedPasses_)
            if (v.turn == game_.turnSerial() && v.x == cell.x && v.y == cell.y) return &v;
        return nullptr;
    }
    SDL_Point viewCell_{-1, -1}, viewPassed_{-1, -1};
    CardView cards_;
    CardShopView cardShop_;
    SelectPlayerView selectPlayer_;
    FlightView flight_;
    NailsView nails_;
    InvestView invest_;
    RisikoView risiko_;
    EstatesView estates_;
    SaveSlots slots_;
    SaveView save_;
    JoinView join_;
    StatView stat_;
    SetupView setup_;
    StagesView stages_;
    OverviewView overview_;
    Settings settings_;
    OptionsView options_;
    FinishView finish_;
    VictoryView victory_;
    BalanceView balance_;
    StageView stage_;
    SubtitleView subtitles_; // after texts_ and text_
    IntroView intro_;
    void prepareSubtitles();
    int seenSpin_ = 0;
    bool filmsQueued_ = false;
    SoundPlayer* sound_ = nullptr;
    bool reelsSounding_ = false;
    bool reelsPending_ = false;
    bool title_ = false;
    std::string picture_;
    bool surroundings_ = false;
    std::array<bool, kPlayerSlots> zoom_{};         // player +0x15 (not saved)
    SDL_Point surroundOrigin_{};                    // DS:956A / 9568 in tiles while in Umfeld
    std::array<SDL_Point, kPlayerSlots> shown_{};   // drawn world pixel of each vehicle
    std::array<int, kPlayerSlots> shownField_{};    // field the drawn position belongs to
    std::array<int, kPlayerSlots> shownJumps_{};    // Game::positionJumps already shown
    std::array<VehicleAir, kPlayerSlots> air_{};    // plane state +0x2D / height +0x2E
    std::array<VehicleAnimation, kPlayerSlots> anim_{}; // animation +0x20 and its frame +0x2C
    int masterStartsShown_ = 0; // Game::masterStartSerial when the frame phases were set
    std::array<bool, kPlayerSlots> airSet_{};
    std::array<bool, kPlayerSlots> stepPending_{};  // a step began, its first tick is still due
    std::array<VehicleLegs, kPlayerSlots> legs_{};  // steps waiting for the drawn arrival (network)
    std::array<SDL_Point, kPlayerSlots> driving_{}; // the point the drive went to last frame
    std::vector<FieldMark> fieldMarks_;              // followFieldMarks
    void registerStep(int player, int from, int to, int ticks, Uint32 now); // game_screen_drive.cpp
    void driveVehicle(int player, int ticks, Uint32 now); // game_screen_drive.cpp
    void startStep(int player, int from, int to, Uint32 now, int pass);
    // seg2:482C / 4A7B: the route arrows of the current vehicle, set when it comes to
    // rest on a field (or a new turn starts there) and cleared when it drives off.
    RouteArrows routeArrows_;
    int arrowsPlayer_ = -1, arrowsField_ = -1, arrowsTurn_ = -1, arrowsDestination_ = -1;
    void updateRouteArrows();
    void drawRouteArrows(const SDL_Rect& target, SDL_Point origin, int z);
    // Umfeld's blinking edge arrows (seg6:3A14); surroundShownAt_ is their last show.
    void drawSurroundingsArrows(const SDL_Rect& target, SDL_Point origin, int z);
    void moveSurroundings(TilePoint to);
    Uint32 surroundShownAt_ = 0;
    int labelField_ = -1; // DS:B632: the field the drive last reached, -1 after leaving one
    int labelTurn_ = -1;  // the turn whose start (seg2:048A) set labelField_
    std::optional<int> hostLabelTurn_; // followLabelTurn
    // Dr. Drago's own vehicle (seg2:9F61): its state, the holder and placement seen,
    // and the frame passes on the animation clock.
    DragoVehicle dragoVehicle_;
    int dragoHolderSeen_ = -1, dragoPlacementsSeen_ = -1, dragoFormChangesSeen_ = 0, dragoHandOversSeen_ = 0;
    uint32_t dragoAnimPass_ = 0;
    bool dragoAnimStarted_ = false;
    DragoAnimState dragoAnchor_;                           // dragoAnimation
    uint32_t dragoSelections_ = 0;                         // DragoVehicle::selections at the anchor
    std::optional<DragoAnimState> hostDrago_;              // followDragoAnimation
    void advanceDrago(int ticks);
    // seg2:1C37 runs per pass the drive seg2:1CB0, then Dr. Drago seg2:9F61: per movement
    // tick of the frame the holder's position and the view after the drive.
    struct DragoPass {
        SDL_Point holder;
        TilePoint origin;
    };
    std::vector<DragoPass> dragoPasses_;
    // Round mp-net-parity8 (drago_rewind.hpp): a followed drive-on from a view point learnt of
    // late runs Dr. Drago's passes again from the frame start not after the owner's pass;
    // dragoLead_ of them come before this frame's, dragoPasses_ holds both.
    DragoRewind dragoRewind_;
    int dragoLead_ = 0;
    std::optional<DragoAnimState> dragoAnimRestore_; // his frames before going back (animateDrago's)
    int prepareDragoPasses(int ticks);
    void noteDragoPass(int player, int pass, SDL_Point at);
    DragoTrailFeed dragoTrailFeed_; // seg2:1FF5 / 20C7
    void queueDragoTrail(int player, int field, int pass);
    void animateDrago(); // his frames only (seg2:4F7D -> AF38 also runs in the balloon's passes)
    // The balloon (seg3:28ED, game_screen_carry.cpp): the flight, the carried player, the
    // player whose turn it was (Tschüss changes the player after it) and the zoom 1.
    static constexpr Uint32 kBalloonFrameMs = 20; // seg6:0CDF(20)
    CarryFlight balloon_;
    int balloonSeen_ = 0, balloonPlayer_ = -1, balloonTurn_ = -1;
    bool balloonZoom_ = false;
    int balloonAnimKey_ = -1; // the carried vehicle's animation +0x20, kept while it flies
    uint32_t balloonPass_ = 0;
    void advanceBalloon();
    void drawBalloon(const SDL_Rect& target, SDL_Point origin, int z);
    bool dragoPlacementHold_ = false;
    void drawDrago(const SDL_Rect& target, SDL_Point origin, int z, const std::vector<DragoVehicle::Sprite>& sprites);
    Uint32 lastAdvance_ = 0;
    Uint32 passesSince_ = 0; // the time this frame's drive counts its passes from (lastAdvance_ before it)
    bool advanced_ = false;                         // lastAdvance_ is set
    PresentationClock clock_;
    // The vehicles' frame animation: AnimationTempo only, so a faster computer turn
    // drives faster without its wheels spinning faster (round 137).
    PresentationClock animClock_;
    MapViewSize viewSize() const;
    TilePoint origin_{};          // DS:956A / 9568 outside Umfeld
    bool originSet_ = false;
    int seenTurn_ = -1, seenCentreSpin_ = -1, centredTurn_ = -1;
    int noticeLimit_ = INT_MAX; // setNoticeLimit
    // The open message, else the next queued one the window may take (below noticeLimit_).
    const Notice* nextNotice() const;
    struct EventFocus { bool active = false; TilePoint saved{}; bool savedSet = false; int x = -1, y = -1; };
    EventFocus focus_;
    const EventScene* scene_ = nullptr;
    std::vector<SceneStep> sceneSteps_;
    size_t sceneCamera_ = 0; // steps whose recentring has been applied
    Uint32 sceneStart_ = 0;
    std::map<std::string, SpriteSet> sceneFrames_; // per SBS file
    Uint32 carry_ = 0;                              // milliseconds not yet spent on a tick
};

struct GameWindowOptions {
    Edition edition = Edition::GermanRetail; // the detected profile (src/edition.hpp)
    int canvasWidth = 0;          // 0: the largest canvas that fits the screen (seg5:1227)
    bool fullscreen = false;      // start in fullscreen (also [Display] Fullscreen)
    int widescreen = -1;          // -1: [Display] Widescreen, 0 off, 1 on (recomp extension)
    int aspectW = 0, aspectH = 0; // widescreen aspect; 0: the display's
    int recompMenuPage = -1;      // open the recomp menu on this page at start
    int windowW = 0, windowH = 0; // initial window size (tests of the scaled output)
    std::string pressKeys;        // --press: scripted keys for smoke tests
    std::string event;            // --event NAME: apply this event at the start (tests)
    int drago = -1;               // --drago FORM: Dr. Drago joins at the start (tests)
    bool smokeTest = false;       // draw `frames` frames and exit
    int frames = 1;
    bool rollAtStart = false;     // spin at once (tests of the slot machine)
    std::string openMenu;         // tests: open this menu resource at the start (e.g. RIGHTBTN)
    bool openCards = false;       // tests: open the card window at the start
    bool holdRight = false;       // tests: the right arrow key is held from the start
    bool openSave = false;
    bool openStatistics = false;  // tests: open Statistik at the start
    bool openSetup = false;       // tests: open the player setup at the start
    // Developer option (--net-port, recomp): the game's TCP port and the LAN discovery's UDP
    // port, for smoke runs beside another network game on one machine.
    uint16_t netPort = 41997;
    bool netTrace = false; // developer option --net-trace: the network game's state on stderr
    // Developer option --shot-every MS: a screenshot whenever the wall clock passes a multiple
    // of MS, numbered by that multiple, so two processes' pictures of one moment pair up.
    uint32_t shotEveryMs = 0;
    uint32_t shotDelayMs = 0; // --shot-delay: a client's shots of the host frames it shows
    // --shot-bmp always|never, --shot-only FILE: which of them are saved as BMP; the stamp with
    // the picture's digest is always written (src/shot_digest.hpp).
    ShotBmp shotBmp = ShotBmp::Always;
    std::set<long long> shotOnly; // ShotBmp::Listed: the picture numbers saved
    bool openStages = false;      // tests: open the stage count window at the start
    bool openOverview = false;    // tests: open Übersicht at the start
    bool openSurroundings = false; // tests: start Umfeld
    bool zoom = false;            // tests: zoom in for the current player
    bool openOptions = false;     // tests: open the options window
    bool demo = false;            // tests: start the demo (title entry Demo)
    bool finish = false;          // tests: show the finish sequence of the destination
    bool victory = false;         // tests: show the victory sequence of the current ranking
    bool balance = false;         // tests: show the year balance (without announcements)
    bool statement = false;       // tests: show STAT with the values of the started game
    bool announce = false;        // tests: show the destination announcement of the game start
    bool cardShop = false;        // tests: open the card shop
    bool selectPlayer = false;    // tests: open the target choice for the other players
    bool flight = false;          // tests: open the Flugzeug booking
    bool nails = false;           // tests: open the Nägel direction choice
    bool invest = false;          // tests: open the investment offer
    bool title = false;           // start with the title menu MAIN (seg8:0DB0)
    bool intro = false;           // play the intro before the title even with ShowIntro=0
    bool noIntro = false;         // skip the intro (seg7:0000) before the title
    bool logo = false;            // tests: keep the loading logo BB.bmp until a key or left click
    bool computerExtraCards = false; // --computer-cards: the recomp extension for this game
    int loadSlot = -1;            // load this save slot first (until the title menu exists)        // tests: open the save dialog at the start
    int openEstates = -1;         // tests: show the town dialog of this town (no stop needed)
    std::string screenshot;       // BMP of the first frame
};

// Opens the game window and runs it until it is closed; returns the exit code.
// `language`: the letter of dat/lan.inf (readLanguageLetter).
int runGameWindow(PlayView& play, const std::filesystem::path& root, char language, const Board& board,
                  const std::vector<Town>& towns, const GameWindowOptions& options);

} // namespace dtvr
