// SPDX-License-Identifier: GPL-3.0-only
// The game window's flow (round 48, split from game_screen.cpp; a class since round
// 127, see game_window.hpp): set-up, title, menu commands and the loop.
#include "game_window.hpp"

#include <fstream>
#include <sstream>

#include <chrono>

#include "board.hpp"
#include "music_menu.hpp"
#include "ne_strings.hpp"
#include "panel.hpp"

#include <ctime>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace dtvr {

int runGameWindow(PlayView& play, const fs::path& root, char languageLetter, const Board& board, const std::vector<Town>& towns,
                  const GameWindowOptions& options) {
    SDL_DisplayMode display{};
    if (SDL_GetDesktopDisplayMode(0, &display) != 0) display.w = 1024, display.h = 768;
    const Settings displaySettings = loadSettings(defaultSettingsFile());
    // The canvas keeps the original size; SDL scales it into the window or the
    // desktop (logical size, black borders) and maps mouse coordinates back. The
    // optional widescreen extension widens it to the display's aspect.
    const bool widescreen = options.widescreen < 0 ? displaySettings.widescreen : options.widescreen != 0;
    const ScreenLayout baseLayout = layoutForScreen(editionProfile(options.edition), display.w, display.h, options.canvasWidth);
    const ScreenLayout wideLayout = widenLayout(baseLayout, widescreenExtra(baseLayout, options.aspectW ? options.aspectW : display.w,
                                                                            options.aspectH ? options.aspectH : display.h));
    // One layout shared by every view (they keep references): the widescreen switch of
    // the recomp menu assigns it while the game runs.
    ScreenLayout layout = widescreen ? wideLayout : baseLayout;
    const bool startFullscreen = options.fullscreen || (displaySettings.fullscreen && !options.smokeTest);
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("DTVR Recomp", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, layout.width,
                         layout.height, SDL_WINDOW_RESIZABLE | (startFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0)),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    if (options.windowW > 0 && options.windowH > 0) SDL_SetWindowSize(window.get(), options.windowW, options.windowH);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    // An accelerated renderer when the system has one (round perf-stutter: SDL's software
    // renderer needs 15-20 ms per frame for the stretched copies at a scaled output, so
    // the game ran at about 20 frames per second in widescreen or at 2x); the software
    // renderer otherwise (dummy driver, no GPU) or with SDL_RENDER_DRIVER=software. The
    // pieces are copied with the same nearest / linear sampling either way.
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE), SDL_DestroyRenderer);
    if (!renderer) renderer.reset(SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_SOFTWARE));
    if (!renderer) throw std::runtime_error(SDL_GetError());
    if (SDL_RendererInfo info{}; SDL_GetRendererInfo(renderer.get(), &info) == 0) std::cout << "Renderer: " << info.name << "\n";
    if (SDL_RenderSetLogicalSize(renderer.get(), layout.width, layout.height) != 0
        || SDL_RenderSetIntegerScale(renderer.get(), displaySettings.integerScale && layout.extra() == 0 ? SDL_TRUE : SDL_FALSE) != 0)
        throw std::runtime_error(SDL_GetError());
    std::vector<uint8_t> language;    // the language file; also holds the texts and menu resources
    if (const fs::path file = findCaseInsensitive(root, languageLibraryPath(languageLetter)); !file.empty()) language = readFile(file);
    // seg5:006E -> 2C33: the game palette DS:A130 from `PAL`, before the logo (seg5:0151) and
    // every other picture (sdl_assets.hpp, setGamePalette).
    if (!language.empty()) {
        std::vector<SDL_Color> colours;
        for (const NeRgb& c : readNePalette(language)) colours.push_back(SDL_Color{c.r, c.g, c.b, 255});
        setGamePalette(std::move(colours));
    }
    BusyCursor busyCursor; // seg5:001B: the busy cursor until seg5:0207 (GameWindow::start)
    // seg5:0151 -> seg6:0A4D("BB.bmp", 0): the Blue Byte logo over the canvas while the
    // rest loads (language file, art, sounds, the intro's files).
    LogoView logo(renderer.get(), root, layout);
    if (logo.show()) logo.present();
    ControllerInput controller; // joystick 1 of the original (seg2:8A30), any SDL game controller
    controller.setMap(displaySettings.pad); // the Steuerung page's remapping (updatePad keeps it current)
    std::map<int, std::string> texts; // language file (texts in UTF-8)
    if (!language.empty())
        for (const auto& [id, raw] : readNeStrings(language)) texts.emplace(id, ansiToUtf8(raw));
    // seg5:1BCF: LoadString(language library, 10) is the main window's title in CreateWindow
    // (seg5:1C06): "D.T.V.R." in rally_d.dat, "Dr. Drago's Madcap Chase" in rally_e.dat.
    if (const auto title = texts.find(10); title != texts.end()) SDL_SetWindowTitle(window.get(), title->second.c_str());
    if (options.loadSlot >= 0) { // before the screen: the drivers' sprites depend on the players
        std::string error;
        const SaveSlots slots(saveDirectory(options.edition), options.edition);
        if (!slots.load(options.loadSlot, play.game(), error))
            throw std::runtime_error("Spielstand " + std::to_string(options.loadSlot) + ": " + error);
        std::cout << "Geladen: " << slots.file(options.loadSlot).string() << "\n";
    }
    GameScreen screen(renderer.get(), root, layout, board, towns, play.game(), std::move(texts), languageLetter);
    // The Flugzeug rows 5602 + i as towns (seg3:32CE: _fstricmp on the names), for the
    // extension's computers; the same mapping as the booking below.
    play.game().setAirports(flightAirports(screen.texts(), towns));
    // Tschüss / Flugzeug avoid the map view of the original canvas (seg2:46C8), not
    // the widescreen extension's wider map.
    play.host().setMapCanvas(baseLayout.baseWidth);
    // [Setup] Colorcycle is a rule input of the game (seg5:186A reads DS:B5DC).
    play.host().setColorcycle(screen.settings().value[Settings::Colorcycle] != 0);
    // The command-line game (not a loaded one) takes the extension from the settings.
    if (options.loadSlot < 0)
        play.host().setComputerExtraCards(screen.settings().computerExtraCards || options.computerExtraCards);
    std::vector<std::string> musicIssues;
    auto musicPacks = discoverMusicPacks(root.parent_path() / "music/packs", musicIssues);
    for (const auto& issue : musicIssues) std::cerr << "Klangset: " << issue << "\n";
    const fs::path musicConfig = defaultSettingsFile().parent_path() / "music.ini";
    MusicPlayer music(std::move(musicPacks), loadMusicPreferences(musicConfig));
    music.setEnabled(screen.settings().value[Settings::Midi] != 0);
    // rally.exe runs the MIDI device at full volume (seg5:2194); the recomp's [Audio]
    // MusicVolume (default 100) sets the music's level, the set's gains its loudness.
    music.setVolume(screen.settings().musicVolume);
    music.interrupt(options.title ? "i" : "a1");
    DisplayControl displayControl(window.get(), renderer.get(), layout);
    ScriptedInput scripted(options.pressKeys); // --press (smoke tests)
    RecompMenuView recompMenu(renderer.get(), root, layout, screen.textRenderer(), DTVR_VERSION); // Esc (recomp)
    recompMenu.setManualSources(languageLetter, screen.spriteLookup()); // the Spielanleitung
    // Declare the audio device after the decoder so it closes before the decoder.
    SoundPlayer sound(root); // WaveMix (seg1:2C9B)
    sound.setMusic(&music.stream());
    screen.setSound(&sound);
    ScreenKeyboardView keyboard(renderer.get(), root, layout, screen.textRenderer()); // names by pad (recomp)
    keyboard.setSprites(screen.spriteLookup());
    GameWindow flow({play, towns, options, window.get(), renderer.get(), layout, baseLayout, wideLayout, language, screen,
                     music, musicIssues, musicConfig, sound, controller, displayControl, scripted, recompMenu, logo, busyCursor,
                     keyboard});
    return flow.run();
}

GameWindow::GameWindow(const GameWindowResources& r)
    : play_(r.play), towns_(r.towns), options_(r.options), window_(r.window), renderer_(r.renderer), layout_(r.layout),
      baseLayout_(r.baseLayout), wideLayout_(r.wideLayout), language_(r.language), screen_(r.screen), music_(r.music),
      musicIssues_(r.musicIssues), musicConfig_(r.musicConfig), sound_(r.sound), controller_(r.controller),
      displayControl_(r.displayControl), scripted_(r.scripted), recompMenu_(r.recompMenu), logo_(r.logo), busyCursor_(r.busyCursor),
      keyboard_(r.keyboard), menu_(r.screen.menu()),
      cards_(r.screen.cards()), musicEnabled_(r.screen.settings().value[Settings::Midi]),
      finishSeen_(r.play.game().finishSerial()), balanceSeen_(r.play.game().balanceSerial()),
      announceSeen_(r.play.game().announceSerial()), risikoPressSeen_(r.play.game().risikoPressSerial()),
      statementSeen_(r.play.game().statementSerial()), lobby_(r.renderer, r.layout, r.screen.textRenderer()) {
    lobby_.setSprites(screen_.spriteLookup());
    play_.game().setSpinPresentation(true); // moves start after the slot window (seg2:6426)
    play_.game().setArrivalConfirm(true);   // a human accepts the field with Return (seg2:0BC3)
    play_.game().setBalanceWindow(true);    // the year balance's draws follow the show (seg8:8E38 / 9605)
    play_.game().setStatementWindow(true);  // the player change waits for STAT (seg2:07E1, 12A3)
    play_.game().setInvestmentWindow(true); // a computer's offer waits for the human (seg8:6FBF)
    play_.game().setComputerCardWindow(true); // a computer presses its card in the card window (seg3:4161)
    play_.game().setComputerTownWindow(true); // a computer's town plan plays in ESTATES (seg1:49D4)
    play_.game().setComputerShopWindow(true); // a computer's shop plan plays in the card shop (seg3:4266)
    play_.game().setComputerSaleWindow(true); // a computer's forced sale plays in the statistics (seg1:50D1)
}

void GameWindow::start() {
    // The host's view of a remote player's CancelRoll / PressReturn (stage A3b); local
    // commands carry their own values, as before.
    play_.host().setHostView([this] { return screen_.slotReelsDrawn(screen_.presentationNow()); },
                             [this] { return !moving_; });
    busyCursor_.release(); // seg5:0207: the cursor from before, then the logo goes (seg5:020C)
    if (options_.title) play_.restartSessionRandom(); // the start-up game is not the user's: srand's state
    introShown_ = options_.title && (options_.intro || (!options_.noIntro && screen_.settings().showIntro != 0))
                      && screen_.startIntro(play_.game().sessionRandom(), SDL_GetTicks());
    // The intro removes the logo once its files are loaded (seg7:044D), the set-up
    // before the title (seg5:020C); both -> seg6:0B37.
    logo_.hide();
    // A direct start (no title, no menu-only smoke) plays the game it was given; with the
    // title (also while the intro runs) the start-up game is not the user's.
    gameRunning_ = !options_.title && options_.openMenu.empty();
    autosaved_ = play_.game().turnSerial();
    if (options_.title && !introShown_) openTitle();
    if (options_.openSetup) { screen_.setTitle(true); menu_.close(); openPlayerSetup(); } // no recomp choice
    if (options_.openStages) { screen_.setTitle(true); menu_.close(); screen_.stages().open(screen_.settings().rounds); }
    if (!options_.openMenu.empty()) openMenu(options_.openMenu);
    if (options_.openSave) screen_.saveDialog().open(true);
    if (options_.openOverview) screen_.overview().open();
    if (options_.openSurroundings) screen_.startSurroundings();
    if (options_.zoom) screen_.toggleZoom();
    if (options_.openOptions) screen_.options().open(screen_.settings());
    if (options_.recompMenuPage >= 0) {
        recompMenu_.menu().open(menuSettings(), true);
        recompMenu_.menu().focusPage(options_.recompMenuPage);
        recompMenu_.menu().activate(); // into the page's entries
    }
    if (options_.demo) { menu_.close(); command(1024); }
    if (options_.victory) { music_.interrupt("s"); screen_.startVictory(SDL_GetTicks()); }
    if (options_.balance) screen_.startBalance(SDL_GetTicks());
    if (options_.statement) screen_.statement().open(statSheet(play_.game()), SDL_GetTicks());
    if (options_.announce) screen_.startAnnouncement(2, 3, SDL_GetTicks());
    if (options_.cardShop) screen_.cardShop().open(play_.game());
    if (options_.nails) screen_.nails().open(play_.game().nailsDirections());
    if (options_.invest) screen_.invest().open(true, "Vera, ein verrückter Professor fragt Dich, ob Du in seine Forschungen investieren willst.", 50000,
                                                SDL_GetTicks()); // the computer's wait starts now (seg6:0FB4)
    if (options_.flight) screen_.flight().open(play_.game().eastOpen(), play_.game().remainingStages() == 0);
    if (options_.selectPlayer) {
        std::vector<int> others;
        std::array<uint8_t, kPlayerSlots> status{};
        for (int p = 0; p < kPlayerSlots; ++p) {
            status[size_t(p)] = play_.game().players()[size_t(p)].status;
            if (status[size_t(p)] && p != play_.game().currentPlayer()) others.push_back(p);
        }
        screen_.selectPlayer().open(others, status);
    }
    if (options_.finish) screen_.startFinish(play_.game().destination(), play_.game().currentPlayer(), SDL_GetTicks());
    if (options_.openStatistics) screen_.estates().openStatistics(play_.game().currentPlayer());
    if (options_.openCards && cards_.open(play_.game(), 2)) cardWindowState_ = turnState();
    if (options_.rollAtStart && play_.input().act(CommandKind::Roll)) report();
    if (options_.drago >= 0) play_.game().startDrago(options_.drago); // --drago FORM
    if (!options_.event.empty()) { // --event: the name as eventName() gives it
        for (int k = int(EventKind::OpenEast); k <= int(EventKind::FootballClub); ++k)
            if (eventName(EventKind(k)) == options_.event) play_.game().triggerEvent(EventKind(k));
    }
    report();
    heldArrow_ = options_.holdRight ? SDLK_RIGHT : SDLK_UNKNOWN; // seg4:01F2: DS:A77A held
}

bool GameWindow::swallowLogoSkip(const SDL_Event& event) {
    if (logoSkipKey_ != SDLK_UNKNOWN && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
        && event.key.keysym.sym == logoSkipKey_) {
        if (event.type == SDL_KEYUP) logoSkipKey_ = SDLK_UNKNOWN;
        return true;
    }
    if (logoSkipButton_ && event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        logoSkipButton_ = false;
        return true;
    }
    return false;
}

bool GameWindow::waitLogo(bool hold) {
    if (!logo_.shown()) return true;
    if (options_.smokeTest && !hold) return true; // smoke runs keep their frame counts
    for (int frame = 1;; ++frame) {
        const Uint32 now = SDL_GetTicks();
        // Recomp addition: rally.exe has no timer, the logo stays for its loading time.
        if (!hold && now - logo_.shownAt() >= kLogoMinimumMs) return true;
        if (!options_.smokeTest) // keys only; the recomp pad actions wait for the game window
            controller_.update(now, screen_.settings().value[Settings::Joystick] != 0,
                               (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0, PadContext{});
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) { running_ = false; return false; }
            controller_.handleEvent(event);
            if (swallowLogoSkip(event)) continue;
            if (event.type == SDL_WINDOWEVENT) { // WM_ACTIVATEAPP as in handleEvent
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { music_.setFocused(false); sound_.setFocused(false); }
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) { music_.setFocused(true); sound_.setFocused(true); }
            }
            Settings s = screen_.settings(); // F11 / Alt+Enter, F12 (recomp, [Display])
            bool changed = false;
            if (displayControl_.handle(event, s, changed)) {
                if (changed) applySettings(s);
                continue;
            }
            // PICT seg6:0B66: WM_KEYDOWN and WM_LBUTTONDOWN destroy the window (controller
            // buttons arrive as Return / Escape). The rest of that input is dropped.
            // Shift / Ctrl / Alt / GUI alone do not (Alt+Enter is the fullscreen key; Alt is
            // WM_SYSKEYDOWN in rally.exe, which PICT does not handle).
            if (event.type == SDL_KEYDOWN && !isModifierKey(event.key.keysym.sym)) {
                logoSkipKey_ = event.key.keysym.sym;
                return true;
            }
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
                logoSkipButton_ = true;
                return true;
            }
        }
        displayControl_.beginFrame();
        logo_.draw();
        displayControl_.endFrame();
        const bool last = options_.smokeTest && frame >= options_.frames;
        if (!options_.screenshot.empty() && last) displayControl_.screenshot(options_.screenshot);
        SDL_RenderPresent(renderer_);
        if (last) { running_ = false; return false; }
        SDL_Delay(16);
    }
}

// Recomp frame pacing (round perf-stutter): one frame every kFrameMs from its start,
// so the time a frame takes no longer adds to the wait (before: work + 16 ms, measured
// 19-57 ms per frame). The game's own clocks (vehicle ticks, slot machine, windows) run
// on SDL_GetTicks and do not depend on the frame rate.
void GameWindow::waitFrame(Uint32 frameStart) {
    SDL_Delay(frameWaitMs(SDL_GetTicks() - frameStart, kFrameMs));
}

long long GameWindow::wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Developer aid (--shot-every MS, recomp): the frames of every process on this machine start
// on the wall clock's grid of kFrameMs, so two processes draw at the same instant (unless one
// overran its frame, which the stamp's `wall` shows).
void GameWindow::waitWallFrame() {
    const long long now = wallMs();
    const long long next = (now / kFrameMs + 1) * kFrameMs;
    SDL_Delay(Uint32(std::max(1LL, next - now)));
}

// --shot-every MS: the first frame of every wall-clock period of MS is saved as
// name-<wall time / MS>.bmp, with name-<...>.txt: the frame's start on the wall clock, the
// presentation stamp (GameScreen::presentationStamp, GameWindow::windowStamp) and the digest
// of the picture's pixels (src/shot_digest.hpp). --shot-bmp never / --shot-only FILE save
// no BMP or only the listed numbers; the stamp and its digest are written for every one.
void GameWindow::shootEvery() {
    const long long tick = (frameWall_ - options_.shotDelayMs) / options_.shotEveryMs;
    if (tick == lastShotTick_) return;
    const bool first = lastShotTick_ < 0;
    lastShotTick_ = tick;
    if (first) return;
    const int number = int(tick % 1000000);
    const std::string path = numberedShotPath(options_.screenshot, number);
    Surface shot = displayControl_.capture();
    ScreenRect map, panel;
    digestRegions(layout_, shot->w, shot->h, map, panel);
    const ShotDigest digest =
        digestPixels(static_cast<const uint32_t*>(shot->pixels), shot->w, shot->h, shot->pitch, map, panel);
    const bool bmp = options_.shotBmp == ShotBmp::Always ||
                     (options_.shotBmp == ShotBmp::Listed && options_.shotOnly.count(number));
    if (bmp) DisplayControl::saveBmp(shot.get(), path);
    std::ofstream stamp(path.substr(0, path.find_last_of('.')) + ".txt");
    stamp << "wall=" << frameWall_ << "\n" << windowStamp() << screen_.presentationStamp() << formatDigest(digest);
}

// The window's part of the stamp: the state shown and the windows open.
std::string GameWindow::windowStamp() {
    const Game& g = play_.game();
    std::ostringstream o;
    o << "revision=" << (netClient_ ? netClient_->mirrorRevision() : play_.host().revision()) << "\n";
    // The host frame shown (protocol 12): the host's own, or the one a client took.
    const TickMessage* hostFrame = netClient_ ? netClient_->frame() : nullptr;
    o << "hostframe=" << (netClient_ ? (hostFrame ? hostFrame->hostMs : 0) : frameTicks_) << "\n";
    o << "phase=" << int(g.phase()) << "\ncurrent=" << g.currentPlayer() << "\n";
    o << "menu=" << (menu_.isOpen() ? menu_.name() : "-") << "\n";
    o << "windows=" << screen_.estates().isOpen() << cards_.isOpen() << screen_.cardShop().isOpen()
      << screen_.invest().isOpen() << screen_.statement().isOpen() << (play_.game().phase() == Game::Phase::Risiko)
      << screen_.announcement().active() << screen_.finish().active() << screen_.balance().active()
      << screen_.film().active() << screen_.sight().isOpen() << screen_.selectPlayer().isOpen()
      << screen_.flight().isOpen() << screen_.nails().isOpen() << "\n";
    // Protocol 28: MAIN1's own windows (save dialog and its slot, options, the quit question).
    const bool quit = screen_.messages().question() && screen_.messages().frontText() == 700;
    o << "dialogs=" << screen_.saveDialog().isOpen() << screen_.saveDialog().slot() << screen_.options().isOpen()
      << quit << "\n";
    return o.str();
}

int GameWindow::run() {
    if (!waitLogo(options_.logo)) return 0;
    start();
    for (int frame = 1; running_; ++frame) {
        const Uint32 frameStart = SDL_GetTicks();
        frameTicks_ = frameStart;
        frameWall_ = wallMs();
        updateFrame(frame);
        releaseRisikoInput(); // the next pump after the CHANCE blink, behind its result's messages
        // Protocol 12: the input part of the frame (the host's marker, a client's host input).
        if (netHost_) {
            netHost_->setShow(hostShow()); // what the frame logic changed goes with it
            traceRevision("events");
            netHost_->beginEvents();
        } else if (netClient_) {
            followHost(true);
            traceRevision("events");
        }
        SDL_Event event;
        while (SDL_PollEvent(&event)) dispatchEvent(event); // STAT first: it is modal
        if (!screen_.title()) followFrontMessage(false); // a message the input brought to the front
        displayControl_.beginFrame();
        screen_.draw();
        lobby_.draw();
        screen_.drawOwnQuestion(); // recomp: this machine's own over everything (network game)
        if (!quitAsked_ && !screen_.ownQuestion().open() && (screen_.setup().isOpen() || lobbyKeyboard_ || joinKeyboard_)) keyboard_.draw(); // the quit question takes the input first
        if (recompMenu_.isOpen()) recompMenu_.menu().setMusic(musicMenuState(music_, musicIssues_));
        recompMenu_.draw();
        displayControl_.endFrame();
        const bool last = options_.smokeTest && frame >= options_.frames;
        if (!options_.screenshot.empty() && (last || !options_.smokeTest)) displayControl_.screenshot(options_.screenshot);
        if (scripted_.takeShot() && !options_.screenshot.empty()) // --press Shot: name-N.bmp
            displayControl_.screenshot(numberedShotPath(options_.screenshot, ++shots_));
        if (options_.shotEveryMs && !options_.screenshot.empty()) shootEvery(); // --shot-every
        SDL_RenderPresent(renderer_);
        if (options_.netTrace && SDL_GetTicks() - frameStart > 100) // developer aid: a frame that overran
            std::cerr << "TRACE slow frame=" << frame << " ms=" << SDL_GetTicks() - frameStart << "\n";
        if (last) break;
        if (options_.shotEveryMs) waitWallFrame(); // the frames of every process on one grid
        else waitFrame(frameStart);
    }
    // Protocol 32: the host's user quit (not the end of a --frames run): the game is over
    // for good, the joiners forget their credentials.
    if (netHost_ && !running_) netHost_->endSession();
    // seg5:23A5 (from the main loop's end, seg1:0037 / 00BC): the wait cursor from 23C2
    // while the game shuts down; it stays until the window is gone (SDL frees it at exit).
    if (SDL_Cursor* wait = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT)) SDL_SetCursor(wait);
    return 0;
}

Settings GameWindow::menuSettings() { // the layout in use (--[no-]widescreen may override the setting)
    Settings s = screen_.settings();
    s.widescreen = layout_.width != baseLayout_.width;
    return s;
}

void GameWindow::applySettings(const Settings& s) { // saved; the OPTION window shows the same smoothing
    screen_.applySettings(s);
    screen_.options().setTextSmoothing(s.textSmoothing);
    syncColorcycle();
}

// OPTION's close (seg1:B539 -> seg5:186A(DS:A100, 0)): the game takes [Setup] Colorcycle.
// The game waits while OPTION or the recomp menu is open (modal_), so taking it at every
// change there is the same as taking it at the close.
void GameWindow::syncColorcycle() {
    play_.host().setColorcycle(screen_.settings().value[Settings::Colorcycle] != 0);
}

void GameWindow::report() {
    play_.printLog(std::cout); // the window keeps the original title (text 10)
}

void GameWindow::openMenu(const std::string& name) {
    std::vector<NeMenuItem> items;
    try {
        if (!language_.empty()) items = readNeMenu(language_, name);
    } catch (const std::exception& e) {
        std::cerr << "Menue " << name << ": " << e.what() << "\n";
    }
    // Recomp, a network client's MAIN1 (user decision 2026-12-02): "Spiel speichern" is the
    // host's (the host's game is the one saved) and "Neues Spiel" too (it ends the network
    // game for all); both are grayed there. "Rallye beenden" leaves the network game for that
    // machine; the options stay each machine's own. Protocol 28: another machine shows the
    // owner's MAIN1 as his machine has it (grayed when it is a client's, owner_windows.hpp).
    const bool clientsMenu = replaying_ ? !replayFromHost_ : netClient_ != nullptr;
    if (clientsMenu && name == "MAIN1")
        for (NeMenuItem& item : items)
            if (item.id == 1062 || item.id == 1060) item.flags |= 0x01;
    if (items.empty()) menu_.close();
    else menu_.open(name, std::move(items));
}

// The turn menu ONFIELD opens for a human player before the spin (seg2:0864 ->
// seg2:068F) while no other window is open.
std::array<int, 4> GameWindow::turnState() {
    const Game& g = play_.game();
    const int p = g.currentPlayer();
    return std::array<int, 4>{p, int(g.phase()), g.spinSerial(), p >= 0 ? g.handCount(p) : 0};
}

bool GameWindow::computerTurnMenuDue() {
    const Game& g = play_.game();
    return g.phase() == Game::Phase::Roll && g.currentPlayer() >= 0 && g.isComputer(g.currentPlayer())
           && !g.computerTurnRunning() && !g.spinPending() && !awaitingMirror();
}

// RECOMP (round mp-net-parity4, tester's F7): a network client's game is its own default game
// until the host's first mirror has come; no turn menu opens from it. A resumed game saved
// mid-move (phase 1 / 2) opened ONFIELD of that default game (phase 0) at the client and kept
// it, where the host, as hotseat, opens none (Game::resumeLoaded: only a spin-phase save
// runs the turn start seg2:0407, and ONFIELD comes from seg2:068F after it).
bool GameWindow::awaitingMirror() const { return netClient_ && !netClient_->mirrored(); }

bool GameWindow::turnMenuDue() {
    const Game& g = play_.game();
    // Recomp: a network client waits for the host's answer to its own command first (its
    // mirror still shows the state before the Würfeln it chose), every window for the
    // state of another owner's input it replayed (awaitingOwner). A network player's menu
    // opens on every machine, as on the one hotseat screen (protocol 11).
    // An owner's MAIN1 is open on every machine meanwhile (protocol 28, owner_windows.hpp).
    return g.phase() == Game::Phase::Roll && g.currentPlayer() >= 0 && !g.isComputer(g.currentPlayer())
           && !(netClient_ && netClient_->awaitingHost()) && !awaitingOwner() && !awaitingMirror();
}

void GameWindow::openTitle() { // seg8:03AB / 0DB0: TITEL and the menu MAIN
    endNetworkGame(); // recomp: the title ends a network game (no load into it)
    screen_.setTitle(true);
    gameRunning_ = false; // the game behind the title is no game of the user's (no autosave)
    stopMusic_ = StopMusic{}; // seg4:075B: no seg1:275E of the game follows (the music goes on)
    openMenu("MAIN");
    // seg8:0DE7: "Spiel fortsetzen" (position 1) is grayed without an autosave: profile
    // Save/AS (DS:1864 / DS:1861, seg5:22C0) 0 -> seg6:156D, EnableMenuItem(MAIN, 1,
    // MF_BYPOSITION | MF_GRAYED = 0x401) at seg6:159F; else seg6:15BC enables it. Recomp
    // (user decision 2026-11-26): enabled while this edition has any save, the autosave
    // or a slot, since Continue loads the newest of them (docs/save-format.md "Continue").
    if (menu_.isOpen() && !screen_.saveSlots().hasContinue()) {
        std::vector<NeMenuItem> items;
        try { items = readNeMenu(language_, "MAIN"); } catch (const std::exception&) {}
        if (items.size() > 1) items[1].flags |= 0x01;
        menu_.open("MAIN", std::move(items));
    }
}

// `fresh`: a new game announces its first destination (seg4:0E92 -> seg7:372F(2)).
// Otherwise a game was loaded (SaveSlots::load / loadAuto, Game::resumeLoaded).
void GameWindow::startGame(bool fresh) {
    screen_.setTitle(false);
    play_.resetControls(); // the slots of the new or loaded game (stage A2)
    screen_.reloadMap(); // europe.map afresh for every new or loaded game (R seg5:182F)
    syncColorcycle();    // seg5:186A(.., 1) of the start reads the current [Setup] Colorcycle
    stopMusic_ = StopMusic{}; // nothing of an earlier game is due any more
    // seg4:0E76 (new) and seg4:0630 (loaded) call the turn start seg2:0407 directly; only
    // the player change writes the autosave (seg2:0837 -> seg8:A870), so not this turn.
    gameRunning_ = true;
    autosaved_ = play_.game().turnSerial();
    firstAnnounceDue_ = false;
    if (fresh) {
        // Recomp: a network client's game is its own until the host's mirror has come; it
        // announces the host's destination with the host's light (GameWindow::followHost).
        if (netClient_) firstAnnounceDue_ = true;
        else beginStartAnnouncement(true, 0);
    } else {
        // seg4:069B / 061D: no cue a1, only seg1:275E: the next background cue g0-g5 from
        // zero. Its DS:A111 = 6 holds the turn-based change for six player changes, as
        // the player's hold from the turn the cue starts at.
        music_.turn(play_.game().eventClock().turns);
        music_.nextBackground();
    }
    screen_.loadDriverSprites();
    report();
}

// `show` false: a client whose host has already passed the start announcement counts it
// as skipped (the host's skip applies to all, user decision 2026-12-01).
void GameWindow::beginStartAnnouncement(bool show, uint32_t seed) {
    if (show) {
        screen_.startAnnouncement(2, 3, SDL_GetTicks(), seed, netClient_ != nullptr);
        shows_.announceSeed = screen_.announcement().lightSeed(); // recomp: for the clients
    }
    ++shows_.announceSerial; // recomp: counted for a network game's clients
    music_.interrupt("a1"); // seg4:0E8A, starting a game
    stopMusic_.afterAnnouncement = true; // seg4:0EB5: seg1:275E after seg7:372F(2)
}

// `shared`: the owner's question of a network game (Q, 1064), shown on every machine
// (protocol 28); his input answers it there too (game_window_share.cpp).
void GameWindow::askQuit(bool reopenMain, bool shared) {
    Notice q{700, {}};
    q.buttons = 4;
    if (ownQuestionApart(netHost_ || netClient_, shared)) { // recomp: over the shared windows, which stay
        if (!screen_.ownQuestion().open()) screen_.ownQuestion().push(q);
        return;
    }
    screen_.messages().push(q);
    quitReopensMain_ = reopenMain;
    quitAsked_ = true;
    quitShared_ = shared && (netHost_ || netClient_);
    menu_.close();
}

// RECOMP (protocol 28): the owner's quit question, replayed here; only his answer closes it
// (handleQuestion), and its Yes leaves no game here.
void GameWindow::viewQuit(bool reopenMain) {
    Notice q{700, {}};
    q.buttons = 4;
    screen_.messages().push(q);
    ownerWindows_.questionAsked(replaySlot_, reopenMain);
    menu_.close();
}

// Recomp (round E3): loading a save of another edition fails with a message in the
// window (docs/save-format.md "Editions"); `edition` is the save's id, empty for none.
void GameWindow::foreignSaveNotice(const std::string& edition) {
    if (edition.empty()) return;
    NoticeArg text;
    text.text = foreignSaveMessage(screen_.saveSlots().edition(), edition);
    screen_.messages().push(Notice{kRecompNoticeText, {text}});
}

void GameWindow::command(int id) { // WM_COMMAND of the main window (seg4:0B76)
    menu_.close();
    if (newGameChoice(id)) return; // recomp: the items of the new-game choice
    switch (id) {
    case 1020: openNewGameChoice(false); break; // Neues Spiel: seg4:0DA9(0) -> PLAYER; recomp: the choice first
    case 1021: screen_.saveDialog().open(false); break;       // Spiel laden: seg8:B157(0)
    case 1022: { // Spiel fortsetzen: seg8:A8DF(0) loads as.dat; recomp: the newest save
        std::string error;
        int loaded = -1;
        if (screen_.saveSlots().loadNewest(play_.game(), error, &loaded)) {
            if (!error.empty()) std::cerr << "Fortsetzen: uebersprungen: " << error << "\n";
            std::cerr << "Fortsetzen: " << (loaded < 0 ? std::string("Autosave") : "Spielstand " + std::to_string(loaded + 1))
                      << "\n";
            startLoaded(); // recomp: a saved network game asks first
        } else {
            std::cerr << "Fortsetzen: " << error << "\n";
            openTitle();
        }
        break;
    }
    case 1025: askQuit(false); break;                        // Rallye beenden: seg4:0733 -> 073F (0EDF)
    case 1023: case 1063:                                    // Optionen: seg1:ACE7
        if (replaying_) { // protocol 28: the owner's window with his switches, this machine's own kept
            Settings shown = screen_.settings();
            shown.value = unpackSwitches(replayOptions_);
            screen_.options().open(shown);
        } else {
            screen_.options().open(screen_.settings());
        }
        break;
    case 1026: screen_.showPicture(creditsPicture(layout_.edition, screen_.languageLetter())); break; // seg4:070C -> seg6:0A4D
    case 1024: {                                             // Demo: seg4:05A8 -> seg4:0DA9(1)
        // seg2:01AF: slots 0, 2, 4, 6 are computers (zoom 1, 0, 1, 0), no setup dialog.
        std::array<uint8_t, kPlayerSlots> status{2, 0, 2, 0, 2, 0, 2, 0};
        std::array<std::string, kPlayerSlots> names;
        for (int p = 0; p < kPlayerSlots; ++p) names[size_t(p)] = play_.game().playerName(p);
        std::string error;
        // The demo continues the session's generator as well (seg4:0DA9(1)).
        if (!play_.newGame(status, names, error)) { std::cerr << "Demo: " << error << "\n"; openTitle(); break; }
        play_.host().setComputerExtraCards(screen_.settings().computerExtraCards);
        play_.game().setDemo(true); // seg4:05CF: DS:14 = 1
        for (int p = 0; p < kPlayerSlots; ++p) screen_.setZoom(p, p == 0 || p == 4);
        startGame(true);
        break;
    }
    case 1030: if (play_.input().act(CommandKind::Roll)) report(); break;    // Würfeln: seg2:6426(1, 5, 1)
    case 1031:                                               // Karte einsetzen
        if (!play_.input().act(CommandKind::OpenCardWindow)) { openMenu("ONFIELD"); break; } // blocked: menu stays
        if (cards_.open(play_.game(), 2)) cardWindowState_ = turnState(); // seg3:0887(2)
        break;
    case 1033:                                               // Hauptmenü
        openMenu("MAIN1");
        // Recomp (protocol 28): another machine shows the owner's MAIN1 (owner_windows.hpp).
        if (replaying_) ownerWindows_.opened(replaySlot_);
        break;
    case 1064:                                               // Rallye beenden: seg4:082B -> 0837 (0EDF), No: MAIN1 (0851)
        if (replaying_) viewQuit(true);
        else askQuit(true, true);
        break;
    case 1062:                                               // Spiel speichern: seg8:B157(1)
        // Recomp: only the host saves a network game (grayed at a client, openMenu); another
        // machine shows the host's dialog with its labels (protocol 28, shareSaveLabels).
        if (replaying_ ? !replayFromHost_ : netClient_ != nullptr) break;
        screen_.saveDialog().open(true);
        if (replaying_) screen_.saveDialog().awaitLabels();
        else shareSaveLabels();
        break;
    case 1060:                                               // Neues Spiel: seg4:075B, back to the title
        if (replaying_) break; // recomp: the host's (grayed at a client); his leaving ends the network game here
        openTitle();
        break;
    case 1065: break;                                        // Weiter spielen: seg4:0753, ONFIELD again
    case 1066: {                                             // Mitspieler: seg4:0804 -> seg2:51EA(0xFF)
        // Recomp: SELPLAYER is a window of the game; the others open it with the owner's click.
        const Game& g = play_.game();
        std::vector<int> all;
        std::array<uint8_t, kPlayerSlots> status{};
        for (int p = 0; p < kPlayerSlots; ++p) {
            status[size_t(p)] = g.players()[size_t(p)].status;
            if (status[size_t(p)]) all.push_back(p);
        }
        targetCardSlot_ = -2;
        screen_.selectPlayer().open(all, status);
        break;
    }
    case 1032: case 1040: screen_.toggleZoom(); break;       // Zoom: seg6:2E54(3), then centred
    case 1034: case 1041: screen_.overview().open(); break;  // Übersicht: seg1:A240
    case 1035: case 1043: screen_.startSurroundings(); break; // Umfeld: seg6:3C94
    case 1036: case 1042:                                    // Statistik: seg1:4DE5
        screen_.estates().openStatistics(play_.game().currentPlayer());
        break;
    default: break; // Zoom, Übersicht, Umfeld, Statistik, Neues Spiel, Speichern ...: not built yet
    }
}

// seg5:0174: [Setup] ShowIntro plays the intro (seg7:0000) before the title.
} // namespace dtvr
