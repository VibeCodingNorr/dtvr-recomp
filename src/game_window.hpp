// SPDX-License-Identifier: GPL-3.0-only
// The game window's flow around GameScreen (round 48, a class since round 127):
// runGameWindow (game_window.cpp) sets up window, renderer, screen and audio and
// runs a GameWindow over them. Its parts by responsibility:
//   game_window.cpp          menu commands (WM_COMMAND), title, game start, quit
//   game_window_frame.cpp    what happens every frame (notices, films, scenes, automatics)
//   game_window_input.cpp    input of overlays, menus, scenes, map and keys
//   game_window_setup.cpp    PLAYER, the recomp new-game choice and PLAYER as the host's lobby
//   game_window_dialogs.cpp  input of the game's dialogs (cards, towns, flight, Risiko ...)
//   game_window_computer*.cpp a computer driving the windows (card press, town dialog, card shop, forced sale)
#pragma once

#include "busy_cursor.hpp"
#include "computer_replay.hpp"
#include "controller.hpp"
#include "display_control.hpp"
#include "predicted_close.hpp"
#include "game_screen.hpp"
#include "held_input.hpp"
#include "logo_view.hpp"
#include "owner_windows.hpp"
#include "music_player.hpp"
#include "lobby_view.hpp"
#include "net_session.hpp"
#include "osk_view.hpp"
#include "presentation_clock.hpp"
#include "recomp_menu_view.hpp"
#include "scripted_input.hpp"
#include "settings.hpp"
#include "stop_order.hpp"
#include "sale_replay.hpp"
#include "shop_replay.hpp"
#include "town_replay.hpp"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace dtvr {

// A key a computer's executor sends with SendMessage (the replays feed the views with it).
inline SDL_Event keyDownEvent(SDL_Keycode key, SDL_Scancode scancode) {
    SDL_Event e{};
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = key;
    e.key.keysym.scancode = scancode;
    return e;
}

// The resources runGameWindow owns; GameWindow keeps references to them.
struct GameWindowResources {
    PlayView& play;
    const std::vector<Town>& towns;
    const GameWindowOptions& options;
    SDL_Window* window;
    SDL_Renderer* renderer;
    // One layout shared by every view (they keep references): the widescreen switch of
    // the recomp menu assigns `layout` from the other two while the game runs.
    ScreenLayout& layout;
    const ScreenLayout& baseLayout;
    const ScreenLayout& wideLayout;
    const std::vector<uint8_t>& language; // the language file, also its menu resources
    GameScreen& screen;
    MusicPlayer& music;
    const std::vector<std::string>& musicIssues;
    const std::filesystem::path& musicConfig;
    SoundPlayer& sound;
    ControllerInput& controller;
    DisplayControl& displayControl;
    ScriptedInput& scripted;
    RecompMenuView& recompMenu;
    LogoView& logo; // the Blue Byte logo while loading (seg6:0A4D)
    BusyCursor& busyCursor; // the loading cursor, released before the intro / title (seg5:0207)
    ScreenKeyboardView& keyboard; // the on-screen keyboard for names (recomp, pad)
};

class GameWindow {
public:
    explicit GameWindow(const GameWindowResources& resources);
    GameWindow(const GameWindow&) = delete;
    GameWindow& operator=(const GameWindow&) = delete;
    // The states the command line asks for, then the loop; returns the exit code.
    int run();

private:
    // game_window.cpp
    void start();
    // The logo's minimum time (recomp, kLogoMinimumMs) or, with `hold` (--logo), until a
    // key or left click; false when the window was closed.
    bool waitLogo(bool hold);
    static constexpr Uint32 kFrameMs = 16; // recomp frame period (as the former fixed wait)
    static void waitFrame(Uint32 frameStart);
    static long long wallMs();
    static void waitWallFrame();                  // --shot-every: frames on the wall clock's grid
    void shootEvery();                            // --shot-every: numbered screenshot and stamp
    std::string windowStamp();
    long long frameWall_ = 0;                     // the current frame's start on the wall clock
    Uint32 frameTicks_ = 0;                       // the current frame's start (SDL ticks)
    bool swallowLogoSkip(const SDL_Event& event); // the rest of the key / click that ended the logo
    Settings menuSettings();                 // the layout in use (--[no-]widescreen may override the setting)
    void applySettings(const Settings& s);   // saved; the OPTION window shows the same smoothing
    void syncColorcycle();                   // the game takes [Setup] Colorcycle (OPTION's close)
    void report();
    void openMenu(const std::string& name);
    std::array<int, 4> turnState();
    bool turnMenuDue();
    bool computerTurnMenuDue(); // a computer's turn start before its first command
    bool awaitingMirror() const; // a network client before the host's first mirror
    int computerMenuTurn_ = -1, computerMenuFrame_ = 0; // ONFIELD shown at that computer turn
    Uint32 computerMenuAt_ = 0;                         // and when (seg6:1532's wait)
    void openTitle();
    void startGame(bool fresh = false);
    void askQuit(bool reopenMain, bool shared = false);
    void foreignSaveNotice(const std::string& edition); // recomp: the foreign-save message
    void command(int id);
    // game_window_frame.cpp
    void updateFrame(int frame);
    void followFrontMessage(bool unfocus); // game_window_frame.cpp
    ReplayTiming replayTiming() const; // computer_replay.hpp: pause factor, DS:16
    // Recomp: the clock of the computer's replay waits (ONFIELD hold, card press, SELPLAYER,
    // town dialog, card shop, forced sale). Real time at rate 1, but it stands still while
    // the recomp Escape menu is open (rally.exe has no such menu), so no wait fires at once
    // when it closes. Not the presentation clock: the animation tempo must not scale these.
    PresentationClock replayClock_;
    Uint32 replayNow() const { return replayClock_.now(); }
    bool gameWindowOpen(); // a window of rally.exe other than its menus (part of modal_)
    // The INTRO window has gone (its own end or a skip): the title follows at once.
    void finishIntro();
    // game_window_statement.cpp: the monthly statement STAT (seg1:972F)
    void updateStatement();
    bool handleStatementEvent(const SDL_Event& event); // true when STAT took the event
    // game_window_input.cpp
    void handleEvent(const SDL_Event& event);
    void handleRecompMenu(const SDL_Event& event);
    // game_window_lobby.cpp: the network lobby (recomp, stage B3)
    void openLobby(bool hostGame);
    void handleLobbyEvent(const SDL_Event& event);
    void updateLobby();
    void startNetworkGame();
    // game_window_setup.cpp: PLAYER (seg1:0A60) and the recomp new-game choice before it
    void openPlayerSetup(); // 1020's PLAYER as rally.exe opens it
    void openNewGameChoice(bool multiplayer); // recomp (src/new_game_choice.hpp)
    bool newGameChoice(int id);               // true: a choice item (taken)
    bool newGameChoiceEscape(const SDL_Event& event);
    void handleSetupEvent(const SDL_Event& event);
    void openSetupHost();  // recomp: PLAYER as the host's lobby (src/player_lobby.hpp)
    void updateSetupHost();
    void closeSetupHost(); // ends the host, PLAYER and back to the title (cancel)
    void openSetupClient(); // recomp: the join dialog, then PLAYER as the joiner's window
    void startLoaded();         // a loaded game starts; a saved network game asks first (recomp)
    void openSetupHostResume(); // recomp: PLAYER as the host's lobby for the loaded network game
    void handleJoinEvent(const SDL_Event& event);
    void updateJoinDialog(); // the LAN games in the join dialog (recomp)
    void updateSetupClient();
    void handleSetupClient(SetupView::Result r);
    void pushLobbyDialog(const player_lobby::LobbyDialog& dialog); // in the message window INFO (seg6:51EA)
    void answerLobbyQuestion(int variant, bool yes);
    void dropLobbyQuestions();
    bool lobbyEnglish() const;
    std::array<std::string, kPlayerSlots> driverNames() const;
    HelloMessage lobbyHello() const;
    // game_window_rejoin.cpp (recomp, protocol 32): a lost network player takes his driver
    // back. The joiner's Hello with his stored credential for that host (a LAN game's
    // session, else the address and port), the credential kept, the host's part.
    // Connects with this machine's Hello and the stored credential for that host (a LAN
    // game's `session`, else the newest for address and port), which answers only a running
    // game's challenge (protocol 32).
    bool joinGame(const std::string& address, uint16_t port, uint64_t session, std::string& error, bool window);
    void storeCredential(LobbyClient& client);
    void forgetCredential(); // the network game is over for good: its stored credential goes
    uint64_t netSession_ = 0; // the credential's session of the network game joined
    void rejoinedPlayer(int slot, int peer);
    uint8_t rejoinWindows(); // the host: its windows a rejoined window opens too (kRejoin*)
    void rejoinView(const RejoinViewMessage& view);
    void adoptRejoinView(); // the rejoined window, once the host's game is here
    std::optional<RejoinViewMessage> rejoinView_;
    void updateRejoin(); // the host: the LAN answer of a running game, the pause window
    // game_window_net.cpp: the running network game (recomp, stage B4b)
    bool elsewhere(int slot) const;
    void startHostSession(LobbyHost& host);
    void startClientSession(LobbyClient& client);
    void updateNet();
    void shareViewPasses(); // game_window_net.cpp
    void answerPause(const LobbyScreen::Result& r);
    void endNetworkGame(); // recomp: the session ends (title, lost connection)
    void traceNet();       // developer option --net-trace
    // Recomp (protocol 11, the network game as the hotseat screen): the input owner's
    // window input goes to every machine; the others replay it (game_window_share.cpp).
    void dispatchEvent(const SDL_Event& event);
    std::optional<InputMessage> sharedInput(const SDL_Event& event);
    std::optional<InputMessage> windowInput(const SDL_Event& event);
    void replayInput(const InputMessage& input);
    void ownInput(const InputMessage& input);    // a client's own, sent back by the host
    void followHost(bool eventsPart = false);     // a client: the host's show of the frame shown
    static SDL_Event eventOf(const InputMessage& input, SDL_Point& mouse);
    InputWindow inputWindow();                     // the window that takes the mouse now
    AnchorFrame anchorFrame(InputWindow window);   // this machine's geometry of it
    void anchor(InputMessage& input, int x, int y); // a point relative to its window (protocol 13)
    InputMessage placed(InputMessage input);       // and back through this window's geometry
    SDL_Point ownMouse_{0, 0};
    void pointOf(InputMessage& input);           // this window's presentation point
    bool pointReached(const InputMessage& input); // this window has reached the owner's
    bool takeReplay(const InputMessage& input);   // a client: now, or held until reached
    // Protocol 30 (show_skip.hpp): the show in front of this window's input, its count, and a
    // client owner's key or click on it as the ShowSkip input for the host.
    struct ShownShow { SkipShow show; int32_t serial; };
    std::optional<ShownShow> showInFront();
    std::optional<InputMessage> showSkipInput(const SDL_Event& event);
    void updateHeldReplay();
    std::optional<InputMessage> heldReplay_;
    // Recomp (protocol 11): a computer's window operations (town plan seg1:49D4, shop
    // seg3:4266, forced sale seg1:50D1, card press seg3:4161, target choice) are made by the
    // host's window on its clock and counted (ShowState::computerOps).
    // Protocol 14 (round mp-net-computer-catchup): the host sends each step as it makes it
    // (ComputerStepMessage); a client opens the windows and makes the steps as they come
    // (game_window_computer_net.cpp), with the host's results. The counts are traced.
    void computerOpDone() { ++computerOps_; }
    void shareComputerStep(ComputerWindow window, uint8_t op, int value = -1, int aux = -1, uint8_t flags = 0);
    bool takeComputerStep(const ComputerStepMessage& step); // false: held until the drive is there
    bool computerStepReady(const ComputerStepMessage& step);
    void applyComputerStep(const ComputerStepMessage& step);
    void updateHeldComputerStep();
    std::optional<ComputerStepMessage> heldComputerStep_;
    uint32_t computerOps_ = 0, hostComputerOps_ = 0;
    // seg6:0FB4's closes of a computer's messages (Notice::seq): the host's last ones
    // (ShowState::computerClosed) and, at a client, the host's as it sent them.
    std::vector<int32_t> computerClosed_, hostComputerClosed_;
    SDL_Point replayMouse_{0, 0}; // the owner's last replayed mouse position
    void ownerInputDone(uint64_t revision);
    bool awaitingOwner() const;
    int inputOwner();          // the slot whose input seg1:00D2 would take now (DS:94E2)
    void followHostPause(uint8_t lostSlots); // protocol 24: a client's notice of the host's pause
    int sharedOwner();         // STAT's player while it is open, else inputOwner()
    int replaySlot_ = -1;      // the owner whose input is being replayed: not elsewhere then
    bool replaying_ = false;
    bool ownerBusy_ = false;   // a replayed input's InputDone has not come yet
    // RECOMP (protocol 28, owner_windows.hpp): another owner's MAIN1, save dialog, options and
    // quit question shown here; the replayed input's switches and whether it came from the host.
    OwnerWindows ownerWindows_;
    uint16_t replayOptions_ = 0;
    bool replayFromHost_ = false;
    bool quitShared_ = false;      // this machine's quit question is its owner's (Q, 1064): shared
    void shareOptions();           // the owner's options opened again (his recomp menu changed them)
    void shareSaveLabels();        // the host's save dialog: its slot labels for the others
    void viewQuit(bool reopenMain); // the owner's quit question, shown here
    bool sharedQuestion();          // the quit question in front is the owner's (shared / viewed)
    bool viewerDrops(const SDL_Event& event); // this machine's input into the owner's windows
    void closeOwnerWindows();       // his machine is gone: his windows with it
    void postForcedClose();        // seg1:58A7 / 58BB: the two VK_BACK to the forced sale dialog
    void sharePostedClose();       // the owner's posted close in his stream (protocol 26)
    void updateOwnerWindows();     // per frame
    uint64_t ownerAwait_ = 0;  // the revision its commands produced
    uint32_t showSeen_ = 0;    // the host's ShowMessages taken (its clock)
    void followHostSettings(const ShowState& host);
    std::optional<Settings> localSettings_; // a client's own [Setup] while it shows the host's
    std::string lastTrace_;
    uint64_t tracedRevision_ = 0;
    uint64_t tracedChecks_ = 0; // --net-trace: the digests compared, in hundreds (protocol 31)
    void traceRevision(const char* part); // --net-trace: the revision shown, with the frame's clock
    int shots_ = 0;        // --press Shot screenshots taken
    long long lastShotTick_ = -1; // --shot-every
    void scriptedDrive(bool hold); // --press Drive / DriveStop
    SDL_Keycode scriptedDriveKey_ = SDLK_UNKNOWN;
    int driveTurn_ = -1;
    std::map<int, int> driveVisits_; // --press Drive: fields visited in this turn
    ShowState hostShow();                       // recomp: the host's presentations for the clients
    ShowState shows_; // recomp: presentations this window started in a network game (counts)
    void followHostShow(const ShowState& host); // recomp: a client follows them
    // RECOMP: a client's start announcement waits for the host's state and the host's start
    // (its destination and light seed); see beginStartAnnouncement.
    bool firstAnnounceDue_ = false;
    bool mirrorAnimsRestarted_ = false; // a client: restartVehicleAnimations at the first mirror
    void beginStartAnnouncement(bool show, uint32_t seed); // seg4:0E92 -> seg7:372F(2)
    // The light seed an announcement may start with now: 0 (this window's own) locally and at
    // the host; at a client the host's, once the host's window runs that announcement.
    std::optional<uint32_t> announceSeedReady() const;
    void desktopClose(); // SDL_QUIT: through the quit question (recomp)
    void handleQuestion(const SDL_Event& event); // Yes / No message (texts 600, 700)
    void handleOwnQuestion(const SDL_Event& event); // this machine's own quit question (network)
    void handleKey(const SDL_Event& event);
    // seg1:00D2 -> 01D7: drops a human's keys and buttons on a computer's turn (true: taken),
    // with the demo end or the takeover; computerInputFiltered: seg2:5C02 with DS:94C4.
    bool computerTurnFilter(const SDL_Event& event);
    bool computerInputFiltered(bool network = true);
    void mainWindowReturn(); // seg4:01EA -> seg2:0BC3 (keyboard, pad, MCTRL)
    bool mainWindowCommand(SDL_Keycode key); // arrows, Risiko keys: commands (game_window_input.cpp)
    // game_window_dialogs.cpp: true when a game dialog took the event
    bool handleGameDialog(const SDL_Event& event);
    // The CHANCE blink (seg7:6A76-6ABB) waits with seg6:0CDF and repaints only, without a
    // message pump: keys and clicks stay queued (queueRisikoInput) and reach the windows
    // in their order at the next pump, after the blink (releaseRisikoInput).
    bool queueRisikoInput(const SDL_Event& event);
    void releaseRisikoInput();
    // The investment offer (seg8:6FBF): opening for a loaded pending offer and the
    // computer's timeout (seg6:0FB4) each frame; finishInvest applies an answer.
    void updateInvest();
    void finishInvest(const InvestView::Result& r);
    bool handleCardWindow(const SDL_Event& event);
    // game_window_computer.cpp: a computer's card press in the card window (seg3:4161)
    void updateComputerCard();
    ReplayCursor cardPress_;
    ReplayCursor targetChoice_; // SELPLAYER for the computer's target (seg2:5546)
    int cardPressTurn_ = -1; // the turn serial of the running press
    // game_window_computer_town.cpp: a computer's town plan in the town dialog (seg1:49D4)
    void updateComputerTown();
    uint8_t performTownOp(const TownReplayOp& op); // the step's kStepActed / kStepResult
    TownDialogReplay townReplay_;
    int townReplayTurn_ = -1; // the turn serial of the running replay
    // game_window_computer_shop.cpp: a computer's card shop plan in the card shop (seg3:4266)
    void updateComputerShop();
    uint8_t performShopOp(const CardShopOp& op); // kStepActed / kStepResult / kStepExtra
    CardShopReplay shopReplay_;
    int shopReplayTurn_ = -1; // the turn serial of the running replay
    // game_window_computer_sale.cpp: a computer's forced sale in the statistics (seg1:50D1)
    void updateComputerSale();
    uint8_t performSaleOp(const ForcedSaleOp& op); // kStepActed / kStepResult / kStepExtra
    ForcedSaleReplay saleReplay_;
    int saleReplayTurn_ = -1; // the turn serial of the running replay
    // A forced sale's result: sounds, the list, report; true when it lifted the lock
    // (seg1:5896 then waits seg6:0F60(0x2EE) inside the window procedure).
    // A network client passes the host's row count and whether the lock was lifted.
    bool forcedSellDone(bool sold, int count = -1, int unlocked = -1);
    bool handleCardShop(const SDL_Event& event);
    // a purchase / sale: sounds, the list, report (not for an outcome predicted here)
    void cardShopDone(bool sale, bool done, int count = -1, bool handEmpty = false, bool decidedHere = true);
    bool handleEstates(const SDL_Event& event);
    void estatesRowDone(bool done, int count = -1, bool decidedHere = true); // a row's purchase / sale: sounds, VK_DOWN, report
    void openEstateCards(); // the town dialog's Karte (also the pad's Y)
    // game_window_pad.cpp: the game controllers' tick and the recomp pad buttons
    void updatePad();
    PadContext padContext();
    // The on-screen keyboard over PLAYER (recomp): open on the focused name field, input
    // while it is open (true: taken), close with or without the name.
    void openKeyboard();
    bool handleKeyboard(const SDL_Event& event);
    void closeKeyboard(ScreenKeyboardView::Result result);

    PlayView& play_;
    const std::vector<Town>& towns_;
    const GameWindowOptions& options_;
    SDL_Window* window_;
    SDL_Renderer* renderer_;
    ScreenLayout& layout_;
    const ScreenLayout& baseLayout_;
    const ScreenLayout& wideLayout_;
    const std::vector<uint8_t>& language_;
    GameScreen& screen_;
    MusicPlayer& music_;
    const std::vector<std::string>& musicIssues_;
    const std::filesystem::path& musicConfig_;
    SoundPlayer& sound_;
    ControllerInput& controller_;
    DisplayControl& displayControl_;
    ScriptedInput& scripted_;
    RecompMenuView& recompMenu_;
    LogoView& logo_;
    BusyCursor& busyCursor_;
    ScreenKeyboardView& keyboard_;
    MenuView& menu_;
    CardView& cards_;

    int musicEnabled_;
    std::array<int, 4> cardWindowState_{-2, 0, 0, 0}; // turn state when the card window opened
    bool running_ = true;
    int autosaved_ = -1; // turn serial when the game started or was last autosaved
    // A game the user started or loaded (or a direct start without the title): only then
    // is there an autosave (autosaveDue). Not the start-up game behind the intro / title.
    bool gameRunning_ = false;
    std::vector<SoundCue> pendingSounds_;
    Uint32 pauseUntil_ = 0; // end of the running pause cue (seg6:0F60), 0 none
    int noticesTaken_ = 0; // one past the highest notice sequence taken from the game
    int eventMusicNotice_ = -1; // the notice whose closing ends the event music, -1 none
    StopMusic stopMusic_;       // seg1:275E after the finish's reward / the announcement
    std::vector<FilmCue> pendingFilms_;
    HeldInput<SDL_Event> risikoInput_; // held while the blink ran when updateFrame took the notices
    int finishSeen_, balanceSeen_, announceSeen_, risikoPressSeen_; // serials already shown
    bool victoryShown_ = false;
    bool balanceShown_ = false; // a year balance's show was started for Game::Phase::Balance
    int statementSeen_;         // Game::statementSerial already shown
    bool statementShown_ = false; // STAT was opened for Game::Phase::Statement
    PredictedClose investClosed_; // the offer this window answered (its state may follow; predicted_close.hpp)
    PredictedClose forcedClosed_; // the forced sale this window closed (likewise)
    // Once per frame: the guard's cause `stands` in the window's game (predicted_close.hpp).
    void followPredictedClose(PredictedClose& guard, bool stands);
    Uint32 forcedCloseAt_ = 0;  // seg1:589C: when the settled forced sale posts its two VK_BACK
    int shopSerial_ = -1;
    // The town dialog of a stop opens once (turn serial and town; stop_order.hpp).
    int estatesStopSerial_ = -1, estatesStopTown_ = -1;
    bool announceHeld_ = false; // a stage announcement runs: later notices wait for it
    StopSequences stopSequences(); // game_window_frame.cpp
    ModalState modalState();
    int targetCardSlot_ = -1; // hand slot waiting for the target choice (-2: Mitspieler)
    int flightCardSlot_ = -1; // hand slot of the Flugzeug card being booked
    int nailsCardSlot_ = -1;  // hand slot of the Nägel card waiting for a direction
    Uint32 messageShown_ = 0; // when the open message appeared (games of computers)
    Uint32 timeLimitTick_ = 0; // the last second of the time limit timer
    // seg4:0EDF: text 700 with Yes / No (buttons 4); Yes ends the program (DS:88 = 1,
    // WM_CLOSE). From MAIN1 (1064) a No opens MAIN1 again.
    bool quitReopensMain_ = false;
    bool quitAsked_ = false; // text 700 was pushed and not answered yet
    // The recomp menu hid for the quit question of its Pause page and opens again where
    // it was when that question is answered No (CommandPlan::returnAfter).
    bool recompReturn_ = false;
    int sceneSerial_ = -1; // message serial whose event scene has been started
    int sceneNotice_ = -1; // Notice::seq of that scene (protocol 29: the host's for the clients)
    // A new game between PLAYER and TEMP (seg4:0DA9): the setup's slots and names.
    std::array<uint8_t, kPlayerSlots> pendingStatus_{};
    std::array<std::string, kPlayerSlots> pendingNames_;
    bool cardsFromEstates_ = false; // the card window was opened by the town dialog's Karte (mask 1)
    bool introShown_ = false;
    SDL_Keycode logoSkipKey_ = SDLK_UNKNOWN; // ended the logo; its repeats and release are dropped
    bool logoSkipButton_ = false;            // a left click ended the logo; its release is dropped
    SDL_Keycode heldArrow_ = SDLK_UNKNOWN; // seg4:01F2: DS:A77A held
    bool modal_ = false, moving_ = false;  // computed each frame, used by the input
    LobbyView lobby_; // the network lobby (recomp, stage B3)
    std::unique_ptr<NetHostSession> netHost_;     // hosting a running network game (B4b)
    std::unique_ptr<NetClientSession> netClient_; // this window shows a host's game (B4b)
    int remoteSlot_ = -1;                         // the client's own driver, -1 when not a client
    bool lobbyKeyboard_ = false;                  // the on-screen keyboard edits the lobby's name
    bool setupHost_ = false;       // PLAYER is the host's lobby (recomp)
    bool setupClient_ = false;     // PLAYER is the joiner's window (recomp)
    uint16_t lastPort_ = 0; // the join dialog's last port (0: the game port, --net-port)
    std::unique_ptr<LanBrowser> lanBrowser_; // the join dialog's LAN game browser (recomp)
    std::string lanError_;
    static constexpr size_t kJoinGamesShown = 4;
    bool joinKeyboard_ = false;   // the on-screen keyboard edits a join dialog field
    int clientSerial_ = 0;         // its connections, for LobbyDialogs::clientEnd
    player_lobby::LobbyDialogs lobbyDialogs_; // the lobby's questions and messages (recomp)
};

} // namespace dtvr
