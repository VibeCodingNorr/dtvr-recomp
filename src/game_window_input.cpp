// SPDX-License-Identifier: GPL-3.0-only
// Input of the game window (game_window.hpp) in the order of rally.exe's modal
// windows: display keys, the quit question, the filter of a computer's turn (seg1:00D2,
// computerTurnFilter), films, intro, sights, the steering cross, the recomp menu,
// messages, menus, the scenes, the full-canvas windows, the slot machine, overview
// and surroundings, then the game's dialogs (game_window_dialogs.cpp), the map and
// the main window's keys.
#include "game_window.hpp"

#include "input_filter.hpp"
#include "music_menu.hpp"

#include <ctime>
#include <iostream>

namespace dtvr {
namespace {

// Widescreen extension: mouse input of the full-canvas windows drawn in the 4:3 stage.
SDL_Event toStage(SDL_Event event, const ScreenLayout& layout) {
    const int dx = layout.stage().x;
    if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) event.button.x -= dx;
    else if (event.type == SDL_MOUSEMOTION) event.motion.x -= dx;
    return event;
}

bool isArrow(SDL_Keycode k) { return k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT; }
// The main window's WM_KEYDOWN (seg4:0259-02C3) knows only Backspace, Enter, Escape,
// Space, the arrows, Insert / Delete, 1-4, C and Q; every other key goes to
// DefWindowProc. The viewer's other keys (digits 5-0 buying town properties, W, I, N,
// B, T, PgUp / PgDn) must not act in the game window.
bool mainWindowKey(SDL_Keycode key) {
    return key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_BACKSPACE
           || key == SDLK_ESCAPE || isArrow(key);
}

// The Windows 3.1 message of an SDL input event, for seg1:00D2 (input_filter.hpp). F8 is a
// recomp key (the recomp menu's Audio page) and stays out of the filter; a key with Alt
// held, and F10, are WM_SYSKEYDOWN / UP.
PumpMessage pumpMessage(const SDL_Event& event) {
    switch (event.type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        const SDL_Keycode k = event.key.keysym.sym;
        if (k == SDLK_F8) return PumpMessage::Other;
        if ((event.key.keysym.mod & KMOD_ALT) || k == SDLK_F10) return PumpMessage::SysKey;
        return event.type == SDL_KEYDOWN ? PumpMessage::KeyDown : PumpMessage::KeyUp;
    }
    case SDL_TEXTINPUT: return PumpMessage::Char;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        const bool down = event.type == SDL_MOUSEBUTTONDOWN;
        const bool second = event.button.clicks > 0 && event.button.clicks % 2 == 0;
        if (event.button.button == SDL_BUTTON_LEFT)
            return !down ? PumpMessage::LeftUp : second ? PumpMessage::LeftDouble : PumpMessage::LeftDown;
        if (event.button.button == SDL_BUTTON_RIGHT)
            return !down ? PumpMessage::RightUp : second ? PumpMessage::RightDouble : PumpMessage::RightDown;
        if (event.button.button == SDL_BUTTON_MIDDLE) return PumpMessage::MiddleButton;
        return PumpMessage::Other; // X1 / X2: no Windows 3.1 message, no window uses them
    }
    case SDL_MOUSEMOTION: return PumpMessage::MouseMove;
    case SDL_MOUSEWHEEL: return PumpMessage::Wheel;
    default: return PumpMessage::Other;
    }
}

} // namespace

void GameWindow::handleEvent(const SDL_Event& event) {
    SaveView& saveDialog = screen_.saveDialog();
    if (event.type == SDL_QUIT) { desktopClose(); return; }
    if (!replaying_) controller_.handleEvent(event);
    // The held arrow ends with its key-up whichever window is in front (pad release,
    // keyboard), and with the focus (recomp: no key-up arrives while unfocused).
    if (event.type == SDL_KEYUP && event.key.keysym.sym == heldArrow_) heldArrow_ = SDLK_UNKNOWN;
    if (event.type == SDL_WINDOWEVENT) {
        // WM_ACTIVATEAPP (seg4:0CAE): music, voice and effects pause with the focus.
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            music_.setFocused(false);
            sound_.setFocused(false);
            heldArrow_ = SDLK_UNKNOWN;
        }
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) { music_.setFocused(true); sound_.setFocused(true); }
    }
    { // F11 / Alt+Enter, F12 and the window size (recomp, [Display])
        Settings s = screen_.settings();
        bool changed = false;
        if (!replaying_ && displayControl_.handle(event, s, changed)) {
            if (changed) applySettings(s);
            heldArrow_ = SDLK_UNKNOWN;
            return;
        }
    }
    // Recomp: the quit question of a desktop close is drawn over every window
    // (GameScreen::draw) and takes the input before the modal ones (film, sight, MCTRL). In a
    // network game this machine's own stands apart and takes only its input (ownQuestionApart).
    if (ownQuestionTakes(screen_.ownQuestion().open(), replaying_)) {
        handleOwnQuestion(event);
        return;
    }
    if (!replaying_ && quitAsked_ && screen_.messages().question() && screen_.messages().frontText() == 700) {
        handleQuestion(event);
        return;
    }
    if (!replaying_ && lobbyKeyboard_ && handleKeyboard(event)) return; // the lobby's name by the on-screen keyboard
    if (!replaying_ && lobby_.isOpen() && !recompMenu_.isOpen()) { handleLobbyEvent(event); return; } // modal (recomp, B3)
    if (viewerDrops(event)) return;        // protocol 28: the owner's MAIN1 chain shown here takes his input only
    if (queueRisikoInput(event)) return;   // no pump during the CHANCE blink (seg7:6A76)
    if (computerTurnFilter(event)) return; // seg1:00D2 -> 01D7 in every message pump
    if (screen_.film().active() && (event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN))
        return; // the FLIC window runs modally (seg6:0FB4)
    if (screen_.intro().active()) { // seg7:2118, modal
        screen_.intro().handle(event);
        finishIntro(); // a skip: the title before the next paint
        return;
    }
    if (screen_.sight().isOpen()) { screen_.sight().handle(event); return; } // seg6:4DCB, modal
    if (screen_.viewStopped() && event.type == SDL_KEYDOWN
        && (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER)) {
        mainWindowReturn(); // Enter at a view point: seg2:0BC3 -> seg2:16AA -> seg6:4DCB(x, y)
        return;
    }
    if (screen_.mouseControl().isOpen()) { // MCTRL (seg4:103B): the cursor stays in the cross
        bool closed = false;
        const SDL_Keycode key = screen_.mouseControl().handle(event, closed);
        if (key == SDLK_RETURN) mainWindowReturn(); // seg4:11B3 posts it to the main window
        else if (key != SDLK_UNKNOWN && mainWindowCommand(key)) report();
        if (event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEBUTTONDOWN
            || event.type == SDL_MOUSEBUTTONUP || closed)
            return;
    }
    // F8: Audio of the recomp menu, except where rally.exe's button windows use F1-F8
    // (OPTION seg1:B60A, PLAYER); the options window has its own entry for it.
    if (!replaying_ && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F8
        && (recompMenu_.isOpen() || (!screen_.options().isOpen() && !screen_.setup().isOpen()))) {
        if (event.key.repeat) {} else if (recompMenu_.isOpen()) recompMenu_.menu().close();
        else recompMenu_.menu().openAt(menuSettings(), !screen_.title(), "Audio");
        heldArrow_ = SDLK_UNKNOWN;
        return;
    }
    if (recompMenu_.isOpen() && !replaying_) { handleRecompMenu(event); return; }
    if (screen_.carrying()) return; // seg3:2940: DS:96A0 = 0 while the balloon flies
    if (handleKeyboard(event)) return; // the recomp on-screen keyboard over PLAYER
    const bool click = event.type == SDL_MOUSEBUTTONDOWN;
    if (screen_.messages().open() && screen_.eventSceneActive(screen_.sceneNow())) return; // animation first
    if (screen_.messages().question()) { handleQuestion(event); return; }
    if (screen_.messages().open()) {
        // INFO (seg6:5492): WM_KEYDOWN closes only with Return / Space, and Escape /
        // Backspace (after VK_RIGHT for a No), with Plopp02 on channel 0 (seg6:579F ->
        // 5627); the arrows only move between Yes / No, other keys do nothing — a held
        // arrow of the drive does not close an arrival's message. WM_LBUTTONDOWN closes
        // a message without buttons at once, without a sound (seg6:54C0 -> 559F).
        const SDL_Keycode key = event.type == SDL_KEYDOWN ? event.key.keysym.sym : SDLK_UNKNOWN;
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
            screen_.messages().dismiss();
            sound_.play(0, 2);
        } else if (click && event.button.button == SDL_BUTTON_LEFT) {
            screen_.messages().dismiss();
        }
        return;
    }
    if (screen_.joinDialog().isOpen()) { handleJoinEvent(event); return; } // recomp, modal
    if (menu_.isOpen()) {
        // Recomp deviation: in MAIN, Escape would post the checked item "Neues Spiel"
        // (seg5:543D); it opens the recomp menu instead. Other menus keep seg5:543D.
        if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE && menu_.name() == "MAIN") {
            if (!event.key.repeat) recompMenu_.menu().open(menuSettings(), false);
            return;
        }
        if (newGameChoiceEscape(event)) return; // recomp: the new-game choice's way back
        const int id = menu_.handle(event);
        if (const int s = menu_.takeSound(); s >= 0) sound_.play(2, s);
        if (id) command(id);
        else if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE && !event.key.repeat)
            recompMenu_.menu().open(menuSettings(), !screen_.title()); // Escape does nothing here in rally.exe
        return;
    }
    if (screen_.announcement().active()) { // ZIEL seg7:50D6
        if (netClient_) return; // recomp: the host's window skips for all (ShowState, show_skip.hpp)
        const bool key = event.type == SDL_KEYDOWN
                         && (event.key.keysym.sym == SDLK_ESCAPE || event.key.keysym.sym == SDLK_SPACE
                             || event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER);
        if (key || (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT))
            screen_.announcement().skip(SDL_GetTicks());
        return;
    }
    if (screen_.balance().active()) { // a click lets the show master go on (seg8:8D5C)
        if (netClient_) return; // recomp: the host's show, also its owner's ShowSkip (show_skip.hpp)
        const SDL_Keycode k = event.type == SDL_KEYDOWN ? event.key.keysym.sym : SDLK_UNKNOWN;
        const int button = event.type == SDL_MOUSEBUTTONDOWN ? event.button.button : 0;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || button == SDL_BUTTON_LEFT)
            screen_.balance().click(); // seg8:99BA / 99D3
        else if (k == SDLK_ESCAPE || button == SDL_BUTTON_RIGHT)
            screen_.balance().escape(SDL_GetTicks()); // seg8:99AC / 99DC
        return;
    }
    if (screen_.victory().active()) { // seg7:83EE: Esc / Space / Enter or a left click
        if (netClient_) return; // recomp: the host's window skips for all (ShowState, show_skip.hpp)
        if (screen_.victory().closes(event, SDL_GetTicks())) screen_.victory().stop();
        return;
    }
    if (screen_.finish().active()) { // ZIEL seg7:4D0A / 4D35: DS:A29C = 0 ends the loop seg7:3536..3677
        if (netClient_) return; // recomp: the host's window skips for all (ShowState, show_skip.hpp)
        const SDL_Keycode k = event.type == SDL_KEYDOWN ? event.key.keysym.sym : SDLK_UNKNOWN;
        if (k == SDLK_ESCAPE || k == SDLK_SPACE || k == SDLK_RETURN || k == SDLK_KP_ENTER
            || (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)) {
            // seg5:607B(-1) there only repaints PLINFO. The loop's clean-up destroys the
            // window (seg7:3715); ZIEL's WM_DESTROY (seg7:4E28) calls seg1:3C3B, whose
            // waveOutReset stops z.wav (30 s, longer than the scene).
            sound_.stop(0);
            screen_.finish().stop();
        }
        return;
    }
    if (screen_.pictureShown()) { // PICT seg6:0C8E: WM_KEYDOWN and WM_LBUTTONDOWN destroy it
        if (event.type == SDL_KEYDOWN
            || (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)) {
            screen_.closePicture();
            if (screen_.title()) openTitle();
        }
        return;
    }
    if (screen_.options().isOpen()) {
        const OptionsView::Result r = screen_.options().handle(toStage(event, layout_));
        if (const int fx = screen_.options().takeSound(); fx >= 0) sound_.play(2, fx);
        if (r == OptionsView::Result::RecompMenu) { // graphics, sound sets and more (recomp)
            if (!replaying_) recompMenu_.menu().openAt(menuSettings(), !screen_.title(), "Grafik"); // the owner's own
            return;
        }
        // Protocol 28: the owner's options shown on another machine change nothing of its own
        // settings (options are each machine's own, user decision 2026-12-02).
        if (r != OptionsView::Result::None && !replaying_) {
            screen_.applySettings(screen_.options().settings());
            syncColorcycle();
        }
        // seg1:B2FC ff.: switching Wave on opens WaveMix (seg1:2B9A) and, when that works,
        // seg2:BB48 laughs: random(1) of the game's generator (seg6:1343), sound 3 or 29 on
        // channel 5 — also at the title, where the session's generator goes on.
        if (r == OptionsView::Result::Toggled && screen_.options().toggled() == Settings::Wave)
            if (const int laugh = waveSwitchLaugh(screen_.options().settings().value[Settings::Wave] != 0,
                                                  sound_.available(), play_.game().sessionRandom());
                laugh >= 0)
                sound_.play(kDragoLaughChannel, laugh);
        if (r == OptionsView::Result::Close) {
            screen_.options().close();
            if (screen_.title()) openTitle();
        }
        return;
    }
    // SLOT (seg2:6855) has the focus while it is on the map: Enter and Space stop the
    // reels or let it slide out (seg2:6B4A); other input waits (modal).
    // The window captures the mouse (seg2:68CE): a left click anywhere posts Enter
    // (seg2:695C), the right button (also its double click) Backspace (seg2:6970); a
    // second left click of a double click (WM_LBUTTONDBLCLK) is not handled.
    if (screen_.slotActive(screen_.presentationNow()) && !screen_.title()) {
        const Uint32 now = screen_.presentationNow();
        const SDL_Keycode key = event.type == SDL_KEYDOWN && !event.key.repeat ? event.key.keysym.sym : SDLK_UNKNOWN;
        const bool left = event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT
                          && event.button.clicks % 2 == 1;
        const bool right = event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT;
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || left) {
            screen_.slotKey(now);
        } else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || right) {
            // seg2:69AD: only the Würfeln of a human (DS:9AD8, seg2:5C02) is taken back.
            Game& g = play_.game();
            bool reelsDrawn = false;
            if (g.rollCancellable() && !elsewhere(g.currentPlayer()) && screen_.slotCancel(now, reelsDrawn)) {
                // Recomp: a network player's window tells the host first (its view of the reels).
                if (netClient_) netClient_->sendSlotShow(screen_.slotShow());
                if (play_.input().act(CommandKind::CancelRoll, reelsDrawn)) report(); // the turn menu opens again (seg2:068F)
            }
        }
        if (event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN) return;
    }
    if (screen_.overview().isOpen()) { screen_.overview().handle(event); return; }
    if (screen_.handleSurroundings(event)) {
        // Right button (seg6:176E), Enter, Escape or Space left it: no drive from its keys.
        if (!screen_.surroundings()) heldArrow_ = SDLK_UNKNOWN;
        return;
    }
    if (screen_.stages().isOpen()) { // seg8:08D6, modal (seg6:0FB4)
        const StagesView::Result r = screen_.stages().handle(event);
        if (const int fx = screen_.stages().takeSound(); fx >= 0) sound_.play(2, fx);
        if (r == StagesView::Result::Accept) {
            Settings s = screen_.settings(); // seg8:0A6A: [Default] Rounds
            s.rounds = screen_.stages().stages();
            screen_.applySettings(s);
            std::string error;
            if (play_.newGame(pendingStatus_, pendingNames_, error, s.rounds)) {
                play_.host().setComputerExtraCards(screen_.settings().computerExtraCards);
                startGame(true);
            } else { std::cerr << "Neues Spiel: " << error << "\n"; openTitle(); }
        }
        return;
    }
    if (screen_.setup().isOpen()) { handleSetupEvent(toStage(event, layout_)); return; } // seg1:0A60 (game_window_setup.cpp)
    if (saveDialog.isOpen()) { // seg8:B2F0: modal until Ok or Nein
        const SaveView::Result r = saveDialog.handle(event);
        if (r == SaveView::Result::Confirm && !saveDialog.saving()) { // load (title)
            std::string error;
            saveDialog.close();
            if (screen_.saveSlots().load(saveDialog.slot(), play_.game(), error)) startLoaded(); // recomp: asks for a network game
            else { // seg8:B3F9: Zaehler2
                sound_.play(2, 7);
                std::cerr << "Laden fehlgeschlagen: " << error << "\n";
                openTitle();
                foreignSaveNotice(screen_.saveSlots().foreignSlot(saveDialog.slot()));
            }
            return;
        }
        if (r == SaveView::Result::Close && screen_.title()) { saveDialog.close(); openTitle(); return; }
        if (r == SaveView::Result::Confirm && !replaying_) { // protocol 28: the host's dialog shown elsewhere saves nothing there
            std::string error;
            const int slot = saveDialog.slot();
            const bool saved = screen_.saveSlots().save(slot, play_.game(), saveDescription(play_.game(), screen_.texts()), error);
            if (!saved) sound_.play(6, 17); // seg8:B4DC: Fate01 when saving fails
            if (saved)
                std::cout << "Gespeichert: " << screen_.saveSlots().file(slot).string() << "\n";
            else
                std::cerr << "Speichern fehlgeschlagen: " << error << "\n";
        }
        if (r != SaveView::Result::None) saveDialog.close();
        return;
    }
    if (handleGameDialog(event)) return;
    handleKey(event);
}

// seg1:00D2 / 01D7 (input_filter.hpp): every message pump of rally.exe (the main loop
// seg1:0055 / 0071 / 0085 and the modal loop seg6:03F7, seg6:0421 / 0432 / 0470 and 0493 /
// 04A4 / 04E2) gives seg1:00D2 each message first. While the asked player DS:94E2 is a
// computer (seg2:5C02: status 2, also during a Steuerlos drive) and DS:94C4 is set, it
// drops WM_KEYDOWN / KEYUP / CHAR and the mouse buttons 0x201-0x204 / 0x206 whichever
// window is in front (the message window, the offer, the slot machine, ONFIELD, the card
// window, the town dialog, the map and the main window's keys): Return, Space, Backspace,
// 1-4, Insert / Delete, Q, C, the arrows and every click do nothing then. seg1:01D7 gets
// the dropped message and acts only on WM_KEYDOWN VK_ESCAPE or WM_RBUTTONDOWN: without
// humans in a demo (seg2:5C5A, DS:14) it ends the demo (seg2:5CAD: sound 0x10 on channel 0,
// DS:16 = 1); otherwise, outside a demo and without a Steuerlos status in DS:10, the
// computer becomes a human (seg1:0253-027C: the same sound, status 1, DS:A77A = 0,
// seg5:6CE8, seg2:2D8D). Not dropped: WM_SYSKEY* (Alt+F4, seg4:0048), mouse moves, the
// right button's release and the middle button. OUTLINE, OPTION, both ZIEL windows, SIEG
// and BILANZ clear DS:94C4 while they exist: then nothing is dropped and nothing taken over.
// Precedence here: the display keys (F11, Alt+Return, F12) and the desktop quit question
// come first, and an open recomp menu keeps all input (recomp); F8 stays a recomp key. Then
// this, before every game window. The pad's original keys arrive as key events (A Return,
// B Escape as the joystick's button 2, seg2:8BC6, View Backspace, the stick the arrows) and
// are filtered like the keys; its recomp-only actions on original windows are gated in
// padContext, and Start (the recomp menu) stays. STAT filters itself (handleStatementEvent).
bool GameWindow::computerTurnFilter(const SDL_Event& event) {
    if (recompMenu_.isOpen() || replaying_) return false; // a replayed input passed its owner's filter
    const PumpMessage message = pumpMessage(event);
    if (!filterDrops(message) && message != PumpMessage::SysKey) return false;
    if (!computerInputFiltered()) return false;
    if (message == PumpMessage::SysKey) {
        // WM_SYSKEY* passes seg1:00D2. Only Alt+F4 has a handler (the main window's quit
        // question, seg4:0048 -> 0EDF) and goes on as on a human's turn; for the others
        // DefWindowProc does nothing in these windows without a system menu. The rebuild's
        // windows read keys without looking at Alt, so those are swallowed to that effect.
        return event.key.keysym.sym != SDLK_F4;
    }
    if (!reachesTakeOver(message, event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) return true;
    Game& g = play_.game();
    switch (g.computerEscapeAction()) {
    case Game::EscapeAction::DemoEnd: // seg1:021D -> seg2:5CAD
        sound_.play(0, 16);           // seg2:5CC7: seg1:2C9B(0, 0x10, 0), Elefant
        play_.input().act(CommandKind::RequestDemoEnd);
        // Recomp: the title follows at once; rally.exe ends the game at the next player
        // change (seg2:0869 -> WM_COMMAND 0x424) with the shortened waits of DS:16.
        screen_.messages().clear();
        menu_.close();
        openTitle();
        return true;
    case Game::EscapeAction::TakeOver:
        if (play_.host().networkGame()) return true; // recomp: no takeover in a network game
        sound_.play(0, 16); // seg1:0259: seg1:2C9B(0, 0x10, 0), Elefant, before the status
        if (play_.input().act(CommandKind::TakeOverComputer)) {
            heldArrow_ = SDLK_UNKNOWN; // seg1:0272: DS:A77A = 0
            report();
        }
        return true;
    case Game::EscapeAction::None: break;
    }
    return true; // dropped all the same
}

// seg2:5C02(DS:94E2) with DS:94C4 as seg1:00D2 asks it. DS:94E2 is the player of STAT
// during the statement and, while a message of the player change is shown, that message's
// candidate (seg2:074E, as the message window's own timeout asks it).
bool GameWindow::computerInputFiltered(bool network) {
    const Game& g = play_.game();
    FilterWindows w;
    w.noGame = screen_.title();
    w.gameOver = g.phase() == Game::Phase::GameOver;
    w.overview = screen_.overview().isOpen();
    w.options = screen_.options().isOpen();
    w.finish = screen_.finish().active();
    w.announcement = screen_.announcement().active();
    w.victory = screen_.victory().active();
    w.balance = screen_.balance().active();
    const int p = inputOwner();
    // In a network game another machine's player counts like a computer (elsewhere); without
    // `network` only a computer does (seg2:5C02's status 2), for keys rally.exe posts itself.
    return filterApplies(w, p >= 0 && (network ? elsewhere(p) : g.isComputer(p)));
}

int GameWindow::inputOwner() {
    const Notice* shown = screen_.messages().open() ? screen_.messages().front() : nullptr;
    return shown && shown->candidate >= 0 ? shown->candidate : play_.game().escapePlayer();
}

// The Yes / No message window: obstacle question (seg2:2404, text 600) or the quit
// question (seg4:0EDF, text 700).
void GameWindow::handleQuestion(const SDL_Event& event) {
    const int answer = screen_.messages().handle(event);
    if (!answer) return;
    const int text = screen_.messages().frontText();
    const int variant = screen_.messages().front()->variant;
    screen_.messages().dismiss();
    sound_.play(0, 2); // seg6:5627: Plopp02 when the window closes
    if (text == kRecompNoticeText) { // recomp: a question of PLAYER as the lobby
        answerLobbyQuestion(variant, answer == 6);
    } else if (text == 700 && replaying_ && ownerWindows_.question()) { // protocol 28: the owner's, shown here
        if (ownerWindows_.answered(answer == 6)) openMenu("MAIN1"); // his No after 1064 (seg4:0851)
    } else if (text == 700) { // seg4:0F20
        quitAsked_ = false;
        quitShared_ = false;
        if (answer == 6) running_ = false;
        else if (quitReopensMain_) openMenu("MAIN1");
        else if (recompReturn_) { // asked from the recomp menu
            recompMenu_.menu().resume(menuSettings());
            recompReturn_ = false;
        }
    } else if (play_.input().act(CommandKind::AnswerObstacle, answer == 6)) {
        report();
    }
}

// RECOMP (round mp-net-parity13): this machine's own quit question of a network game
// (ownQuestionApart): answered by this machine's input only, as seg4:0F20 answers text 700;
// the shared windows beneath it are left as they are.
void GameWindow::handleOwnQuestion(const SDL_Event& event) {
    MessageView& q = screen_.ownQuestion();
    const int answer = q.handle(event);
    if (!answer) return;
    q.dismiss();
    sound_.play(0, 2); // seg6:5627: Plopp02 when the window closes
    if (answer == 6) {
        running_ = false;
    } else if (recompReturn_) { // asked from the recomp menu
        recompMenu_.menu().resume(menuSettings());
        recompReturn_ = false;
    }
}

// Recomp: closing the desktop window (or SIGINT / SIGTERM, which SDL turns into SDL_QUIT). rally.exe's
// main window (WS_POPUP | WS_CLIPCHILDREN, seg5:1BEA) has no system menu, and its WM_CLOSE
// posts WM_QUIT only after a Yes to the quit question (DS:88, seg4:02F8 / 0F26); without it
// the close is ignored. Here a close asks the same question (text 700, seg4:0EDF); a second
// close while it is pending, or a close during the intro (no game window yet), ends at once.
void GameWindow::desktopClose() {
    if (screen_.intro().active() || (quitAsked_ && screen_.messages().open()) || screen_.ownQuestion().open()) {
        running_ = false;
        return;
    }
    if (recompMenu_.isOpen()) recompMenu_.menu().close(); // the question takes the input
    heldArrow_ = SDLK_UNKNOWN;
    askQuit(false);
}

// The recomp menu over the paused game (docs/pause-menu.md).
void GameWindow::handleRecompMenu(const SDL_Event& event) {
    using Action = RecompMenu::Action;
    const Action a = recompMenu_.handle(event);
    if (a == Action::Changed) {
        applySettings(recompMenu_.menu().settings());
        if (const ScreenLayout& next = screen_.settings().widescreen ? wideLayout_ : baseLayout_;
            next.width != layout_.width) { // widescreen on / off at once
            layout_ = next;
            displayControl_.layoutChanged();
            screen_.layoutChanged();
        }
        displayControl_.apply(screen_.settings());
        if (screen_.options().isOpen() && !ownerWindows_.viewing()) { // shows the same switches
            screen_.options().open(screen_.settings());
            shareOptions(); // protocol 28: the others show them too
        }
    } else if (a == Action::MusicChanged) {
        std::string error;
        if (!applyMusicChoice(music_, recompMenu_.menu().music(), musicConfig_, error))
            std::cerr << "Musik: " << error << "\n";
    } else if (a != Action::None && a != Action::Resume) {
        const CommandPlan plan = planCommand(a);
        if (plan.hide) {
            recompMenu_.menu().close();
            recompReturn_ = plan.returnAfter;
            if (a == Action::OriginalMenu) openMenu("RIGHTBTN");
            else if (a == Action::HostGame || a == Action::JoinGame) openLobby(a == Action::HostGame);
            else if (a == Action::Quit) askQuit(false);
        }
    }
    heldArrow_ = SDLK_UNKNOWN;
}

// seg4:01EA: the main window's Return calls seg2:0BC3 and nothing else. It never ends a
// turn (the field handlers do, seg2:1618) and never rolls. Its game part is
// Game::pressReturn; seg2:0D38 needs the vehicle on the cell grid (seg2:2C0F), so no
// field while it drives. Without an arrival seg2:1625 opens the view point's sights
// (Views on, the cell's pit bit 0x10, seg2:1677 -> seg6:4DCB). The Risiko window takes
// its own keys (seg7:718A), and the main window's keys need a running game (DS:96A0).
void GameWindow::mainWindowReturn() {
    Game& g = play_.game();
    if (screen_.title() || g.phase() == Game::Phase::Risiko) return;
    // seg1:00D2 drops WM_KEYDOWN while seg2:5C02 holds (a computer, or a Steuerlos driver
    // between seg2:0A2F and the Return): the user's Return never reaches seg2:0BC3 then.
    if (g.currentPlayer() >= 0 && elsewhere(g.currentPlayer())) return;
    const bool arrived = play_.input().act(CommandKind::PressReturn, !moving_);
    if (!arrived && screen_.viewStopped()) { // stopped on the (aligned) view point cell
        const SDL_Point c = screen_.viewStopCell();
        screen_.sight().open(c.x, c.y);
    }
    report();
}

// The map and the main window's keys (seg4:018B ff.) when no window took the event.
void GameWindow::handleKey(const SDL_Event& event) {
    const bool click = event.type == SDL_MOUSEBUTTONDOWN;
    if (click && event.button.button == SDL_BUTTON_RIGHT) {
        // The canvas (seg8:018C) and the map window (seg6:1780) send WM_RBUTTONDOWN to the
        // main window, whose handler (seg4:0417, also WM_RBUTTONDBLCLK) posts itself
        // WM_KEYDOWN VK_BACK while DS:96A0 lets keys through (seg4:046C): RIGHTBTN as with
        // the Backspace key below.
        SDL_Event back{};
        back.type = SDL_KEYDOWN;
        back.key.state = SDL_PRESSED;
        back.key.keysym.sym = SDLK_BACKSPACE;
        back.key.keysym.scancode = SDL_SCANCODE_BACKSPACE;
        handleKey(back);
        return;
    }
    if (click && event.button.button == SDL_BUTTON_LEFT && !modal_ && !moving_ && !screen_.title()) {
        // seg6:1798 -> seg4:0F52: a click on the map opens the steering cross there.
        const Game& g = play_.game();
        const ScreenRect map = screen_.layout().mapClient(); // WM_LBUTTONDOWN of the client
        const bool onMap = event.button.x >= map.x && event.button.x < map.x + map.w && event.button.y >= map.y
                           && event.button.y < map.y + map.h;
        if (onMap && !screen_.surroundings() && g.currentPlayer() >= 0 && !elsewhere(g.currentPlayer())
            && (g.phase() == Game::Phase::Move || g.phase() == Game::Phase::Arrived))
            screen_.mouseControl().open(event.button.x, event.button.y);
        return;
    }
    if (event.type != SDL_KEYDOWN) return;
    const SDL_Keycode key = event.key.keysym.sym;
    if (isArrow(key) && play_.game().phase() == Game::Phase::Move) { heldArrow_ = key; return; }
    if (key == SDLK_INSERT || key == SDLK_DELETE) { screen_.toggleZoom(); return; } // seg4:0212
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { mainWindowReturn(); return; } // seg4:01EA
    if (key >= SDLK_1 && key <= SDLK_4) { // seg4:018B -> seg6:0DA0(key - 1, 1): pause and memo
        // Round mp-net-parity13: the owner's key replayed on another machine plays his memo there
        // but leaves that machine's pause alone (owner_windows.hpp pauseKey).
        const PauseKey k = pauseKey(int(key), replaying_);
        if (k.setsPause) {
            Settings s = screen_.settings();
            s.pause = k.pause;
            screen_.applySettings(s);
        }
        sound_.play(0, k.memo); // MEMO01-04 (seg6:0DFD / 0DCA / 0DDB / 0DEC)
        return;
    }
    // Recomp, protocol 28 (user decision 2026-12-09): the owner's question is shown on every
    // machine; only his answer closes it (owner_windows.hpp).
    if (key == SDLK_q && !screen_.title()) { // seg4:0259: Q -> seg4:0EDF
        if (replaying_) viewQuit(false);
        else askQuit(false, true);
        return;
    }
    // WM_SYSKEYDOWN VK_F4 of the main window (seg4:0048): the quit question, also at the
    // title; the SBBUTTON windows swallow it (seg1:0F4B passes on only F10).
    if (key == SDLK_F4 && (event.key.keysym.mod & KMOD_ALT)) { askQuit(false); return; }
    if (key == SDLK_SPACE && play_.game().phase() != Game::Phase::Risiko && !screen_.title()) {
        screen_.centreOnPlayer(); // seg4:01B2 -> seg2:3216, 05A8
        return;
    }
    const bool risiko = play_.game().phase() == Game::Phase::Risiko;
    // seg4:01D1: Escape and Backspace open RIGHTBTN; the recomp menu takes Escape
    // (its entry "Originales Spielmenü" leads to RIGHTBTN).
    if (key == SDLK_ESCAPE && !risiko && !screen_.title() && !event.key.repeat)
        recompMenu_.menu().open(menuSettings(), true);
    else if ((key == SDLK_ESCAPE || key == SDLK_BACKSPACE) && !risiko) openMenu("RIGHTBTN");
    else if (mainWindowKey(key) && mainWindowCommand(key == SDLK_ESCAPE ? SDLK_BACKSPACE : key))
        report();
}

// The game commands of the main window's keys that reach no window (stage A2: formerly
// through PlayView::handleKey, whose terminal keys W, digits, I, N, B, T no longer reach
// the window): an arrow drives (seg4:01EA ff. -> seg2:1E5B), Space and Backspace are
// Risiko's CHANCE and STOP when its window does not hold the focus. Return never gets here
// (mainWindowReturn). True when the key was a game key (the log is printed then).
bool GameWindow::mainWindowCommand(SDL_Keycode key) {
    switch (key) {
    case SDLK_UP: play_.input().act(CommandKind::Step, int(Direction::Up)); return true;
    case SDLK_RIGHT: play_.input().act(CommandKind::Step, int(Direction::Right)); return true;
    case SDLK_DOWN: play_.input().act(CommandKind::Step, int(Direction::Down)); return true;
    case SDLK_LEFT: play_.input().act(CommandKind::Step, int(Direction::Left)); return true;
    case SDLK_SPACE: play_.input().act(CommandKind::RisikoPress); return true;
    case SDLK_BACKSPACE: play_.input().act(CommandKind::RisikoStop); return true;
    default: return false;
    }
}

} // namespace dtvr
