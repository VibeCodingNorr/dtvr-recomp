// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (protocol 11, user goal 2026-12-02: the network game is rally.exe's hotseat
// screen, "keinerlei Improvisationen"): the input owner's window input on every machine.
//
// rally.exe has one screen and one keyboard; seg1:00D2 drops keys and buttons while the
// player it asks (seg2:5C02(DS:94E2)) is a computer. In a network game each machine's
// keyboard belongs to its own player: a machine takes its keys and buttons only while the
// player asked is its own (GameWindow::elsewhere, the same filter), and then sends each one
// to all others before its window handles it, and InputDone after it. The others replay it
// in their windows at that point of their stream (the host relays it before it takes the
// commands that input produced), so every window opens, moves and closes its menus,
// dialogs and messages as the owner's does. Commands come from the owner's machine alone:
// a replayed window's command is not sent (LocalInput). Until the replayed input's
// commands are in the window's game, it opens nothing new by itself (awaitingOwner).
//
// Not shared: the display keys and F8 (each machine's own window; F8 is OPTION's eighth switch
// while it is open, seg1:B60A), the recomp menu, the title's menu MAIN and a quit question of
// this machine's own (desktop close, Alt+F4, the recomp menu). The shows (stage announcement,
// finish, year balance, victory) are the host's, which its ShowState ends at every client; a
// client owner's key or click on them goes to the host as ShowSkip (protocol 30, user decision
// 2026-12-09, show_skip.hpp).
// Protocol 28 (user decision 2026-12-09, owner_windows.hpp): the main menu MAIN1 with what it
// opens (save dialog, options, the quit question of 1064 and Q) is shared like every window of
// the game; the others show it and play the owner's input without his local effects.
#include "game_window.hpp"
// The owner's mouse movement is shared (user decision 2026-12-02); the cursor stays local.

#include <iostream>

namespace dtvr {

void GameWindow::dispatchEvent(const SDL_Event& event) {
    if (swallowLogoSkip(event)) return;
    // seg7:6A76-6ABB (round mp-net-parity11): input of the CHANCE blink waits in the queue for
    // the next pump, whose seg1:00D2 asks DS:94E2 then: after a dark press or the win that is
    // the message window's (41002 / 41003, seg7:6B26 / 6B95), still with the driver, for the
    // next player only after it (seg7:6BC2). The owner is decided at that pump, so the input
    // is held before it is shared (releaseRisikoInput dispatches it again): decided during the
    // blink, the game's next player (a computer) kept it from the host, and the owner's window
    // closed its message alone (Z4_rk1: the host's 41002 stayed open). What is not shared (the
    // display keys, the quit question) stays live as in handleEvent.
    if (risikoInput_.waiting() && windowInput(event) && queueRisikoInput(event)) return;
    if (netClient_) {
        if (const std::optional<InputMessage> skip = showSkipInput(event)) {
            netClient_->sendInput(*skip); // the host's window takes it (replayInput)
            return;
        }
    }
    const std::optional<InputMessage> shared = sharedInput(event);
    if (shared && netClient_) {
        // Protocol 12: a client's own input goes to the host, which takes it into its frame and
        // sends it back in that frame; this window handles it there (ownInput), so every window
        // handles it at the same point of the one presentation.
        netClient_->sendInput(*shared);
        return;
    }
    if (shared && netHost_) netHost_->shareInput(*shared);
    if (!handleStatementEvent(event)) handleEvent(event);
    if (shared && netHost_) netHost_->shareInputDone(shared->slot);
}

// Protocol 12: this client's own input as the host sent it back, in the host frame it took it.
// Protocol 27 (round mp-net-parity11, Z4_umB): the host's window opens nothing new by itself
// until the owner's InputDone (awaitingOwner: his commands may follow); his own window waits
// for the same InputDone, which the host sends back in the frame it took it, so the turn menu
// after his Umfeld opens in the same host frame on both (it opened one or two frames early).
void GameWindow::ownInput(const InputMessage& m) {
    ownerBusy_ = true; // until the host's InputDone (ownerInputDone)
    if (m.kind == InputKind::PostedClose) { // protocol 26: its EndTurn goes out here, before InputDone
        postForcedClose();
    } else if (m.kind != InputKind::Options && m.kind != InputKind::SaveLabels // protocol 28: done before it was sent
               && m.kind != InputKind::ShowSkip) { // protocol 30: the host's window takes it
        const SDL_Event e = eventOf(placed(m), ownMouse_);
        if (!handleStatementEvent(e)) handleEvent(e);
    }
    if (netClient_) netClient_->sendInputDone();
}

// RECOMP (protocol 28, owner_windows.hpp): this machine's owner changed settings in his recomp
// menu over his options window, which opened again with them (handleRecompMenu); the others
// open theirs again with his switches at this point of his stream.
void GameWindow::shareOptions() {
    InputMessage m;
    m.kind = InputKind::Options;
    m.slot = sharedOwner();
    if (m.slot < 0 || m.slot >= kPlayerSlots || play_.game().isComputer(m.slot) || elsewhere(m.slot)) return;
    pointOf(m);
    if (netClient_) {
        netClient_->sendInput(m); // back from the host as ownInput: nothing more to do then
    } else if (netHost_) {
        netHost_->shareInput(m);
        netHost_->shareInputDone(m.slot);
    }
}

// RECOMP (protocol 28): the host's save dialog (only the host saves a network game) opened
// in its owner's MAIN1: the nine labels it shows, from this machine's save directory, go to the
// others with his click's input (before its InputDone), so theirs show the same slots.
void GameWindow::shareSaveLabels() {
    if (!netHost_ || replaying_) return;
    InputMessage m;
    m.kind = InputKind::SaveLabels;
    m.slot = sharedOwner();
    if (m.slot < 0 || m.slot >= kPlayerSlots) return;
    pointOf(m);
    const std::vector<SaveView::Label> labels = screen_.saveDialog().labels(screen_.saveSlots());
    for (size_t i = 0; i < labels.size() && i < kSaveLabels; ++i) {
        std::string text = labels[i].text;
        if (text.size() > kMaxSaveLabelBytes) text.resize(kMaxSaveLabelBytes);
        m.texts.push_back(std::move(text));
        if (labels[i].foreign) m.key |= 1 << i;
    }
    m.texts.resize(kSaveLabels);
    netHost_->shareInput(m); // no InputDone of its own: the click's follows
}

// seg1:58A7 / 58BB: the settled forced sale posts VK_BACK twice to the dialog itself
// (PostMessage to its hWnd): a key that reaches the destroyed dialog is lost, and seg1:00D2
// drops both on a computer's turn.
void GameWindow::postForcedClose() {
    EstatesView& estates = screen_.estates();
    if (!estates.isOpen() || !estates.forced()) return;
    for (int i = 0; i < 2 && estates.isOpen() && !computerInputFiltered(false); ++i)
        handleEstates(keyDownEvent(SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE));
}

// RECOMP (protocol 26, round mp-net-parity10): in a network game the posted keys belong to the
// owner's window like his own input (protocol 11): his machine sends them into his stream, the
// others post them at that point of it (replayInput), and his InputDone follows the EndTurn
// they produced. A window that closed on them learns from that InputDone whether the host
// refused the EndTurn (predicted_close.hpp) and opens the forced sale again with the owner's.
void GameWindow::sharePostedClose() {
    InputMessage m;
    m.kind = InputKind::PostedClose;
    m.slot = sharedOwner();
    if (m.slot < 0 || m.slot >= kPlayerSlots) return;
    pointOf(m);
    if (netClient_) {
        netClient_->sendInput(m); // posted when the host sends it back (ownInput)
    } else if (netHost_) {
        netHost_->shareInput(m);
        postForcedClose();
        netHost_->shareInputDone(m.slot);
    }
}

// Per frame: the owner's MAIN1, save dialog, options and quit question shown here closed.
void GameWindow::updateOwnerWindows() {
    if (!netHost_ && !netClient_) {
        ownerWindows_.reset();
        return;
    }
    ownerWindows_.update((menu_.isOpen() && menu_.name() == "MAIN1") || screen_.saveDialog().isOpen()
                         || screen_.options().isOpen());
}

// The owner's machine is gone while his windows are shown here: they go with it (nobody else
// may answer them; the host's pause question follows, protocol 24).
void GameWindow::closeOwnerWindows() {
    if (!ownerWindows_.viewing()) return;
    if (menu_.isOpen() && menu_.name() == "MAIN1") menu_.close();
    screen_.saveDialog().close();
    screen_.options().close();
    if (ownerWindows_.question() && screen_.messages().question() && screen_.messages().frontText() == 700)
        screen_.messages().dismiss();
    ownerWindows_.reset();
}

// The quit question in front is the owner's of a network game: his own here (Q, 1064), or
// his shown on another machine.
bool GameWindow::sharedQuestion() {
    if (!screen_.messages().question() || screen_.messages().frontText() != 700) return false;
    return (quitAsked_ && quitShared_) || ownerWindows_.question();
}

// This machine's own key, button or mouse movement while the owner's windows are shown here:
// they take only his input (seg1:00D2's rule for the network game). OPTION clears DS:94C4
// (input_filter.hpp), so its window would take it. The recomp menu and the display keys stay.
bool GameWindow::viewerDrops(const SDL_Event& event) {
    if (replaying_ || !ownerWindows_.viewing()) return false;
    return windowInput(event).has_value();
}

SDL_Event GameWindow::eventOf(const InputMessage& m, SDL_Point& mouse) {
    SDL_Event e{};
    switch (m.kind) {
    case InputKind::KeyDown:
    case InputKind::KeyUp:
        e.type = m.kind == InputKind::KeyDown ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.state = m.kind == InputKind::KeyDown ? SDL_PRESSED : SDL_RELEASED;
        e.key.repeat = m.repeat ? 1 : 0;
        e.key.keysym.sym = SDL_Keycode(m.key);
        e.key.keysym.scancode = SDL_GetScancodeFromKey(e.key.keysym.sym);
        e.key.keysym.mod = m.mod;
        break;
    case InputKind::ButtonDown:
    case InputKind::ButtonUp:
        e.type = m.kind == InputKind::ButtonDown ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        e.button.state = m.kind == InputKind::ButtonDown ? SDL_PRESSED : SDL_RELEASED;
        e.button.button = m.button;
        e.button.clicks = m.clicks;
        e.button.x = m.x;
        e.button.y = m.y;
        break;
    case InputKind::Wheel:
        e.type = SDL_MOUSEWHEEL;
        e.wheel.x = m.x;
        e.wheel.y = m.y;
        break;
    case InputKind::Motion:
        e.type = SDL_MOUSEMOTION;
        e.motion.state = m.button;
        e.motion.x = m.x;
        e.motion.y = m.y;
        e.motion.xrel = m.x - mouse.x;
        e.motion.yrel = m.y - mouse.y;
        mouse = SDL_Point{m.x, m.y};
        break;
    case InputKind::Options: break;    // no event (replayInput)
    case InputKind::SaveLabels: break; // no event (replayInput)
    case InputKind::PostedClose: break; // no event (postForcedClose)
    case InputKind::ShowSkip: // protocol 30: the owner's key or click on a show
        if (m.button) {
            e.type = SDL_MOUSEBUTTONDOWN;
            e.button.state = SDL_PRESSED;
            e.button.button = m.button;
            e.button.clicks = 1;
        } else {
            e.type = SDL_KEYDOWN;
            e.key.state = SDL_PRESSED;
            e.key.repeat = m.repeat ? 1 : 0;
            e.key.keysym.sym = SDL_Keycode(m.key);
            e.key.keysym.scancode = SDL_GetScancodeFromKey(e.key.keysym.sym);
        }
        break;
    }
    return e;
}

std::optional<InputMessage> GameWindow::sharedInput(const SDL_Event& event) {
    std::optional<InputMessage> m = windowInput(event);
    if (!m) return std::nullopt;
    const Game& g = play_.game();
    const int p = sharedOwner();
    if (p < 0 || p >= kPlayerSlots || g.isComputer(p) || elsewhere(p)) return std::nullopt; // not ours to give
    m->slot = p;
    pointOf(*m);
    return m;
}

// Protocol 30: the show handleEvent gives this input to (its order: nothing of the windows
// before it in front), with this window's count of it (ShowState; the victory has none).
std::optional<GameWindow::ShownShow> GameWindow::showInFront() {
    if (screen_.title() || lobby_.isOpen() || recompMenu_.isOpen() || screen_.ownQuestion().open() || quitAsked_
        || screen_.statement().isOpen() || screen_.saveDialog().isOpen() // STAT first (dispatchEvent)
        || keyboard_.isOpen() || screen_.film().active() || screen_.intro().active() || screen_.sight().isOpen()
        || screen_.mouseControl().isOpen() || screen_.carrying() || screen_.messages().open()
        || screen_.joinDialog().isOpen() || menu_.isOpen())
        return std::nullopt;
    if (screen_.announcement().active()) return ShownShow{SkipShow::Announcement, shows_.announceSerial};
    if (screen_.balance().active()) return ShownShow{SkipShow::Balance, shows_.balanceSerial};
    if (screen_.victory().active()) return ShownShow{SkipShow::Victory, 0};
    if (screen_.finish().active()) return ShownShow{SkipShow::Finish, shows_.finishSerial};
    return std::nullopt;
}

// Protocol 30 (user decision 2026-12-09, show_skip.hpp): this client's player is the input
// owner and presses a key or button the show in front takes (handleEvent: ZIEL seg7:4D0A /
// 4D35, SIEG seg7:7DEA / 7E16, BILANZ seg8:99AC-99DC): the ShowSkip for the host. Any other
// input on a show does nothing (it is not sent).
std::optional<InputMessage> GameWindow::showSkipInput(const SDL_Event& event) {
    if (!netClient_) return std::nullopt;
    const std::optional<ShownShow> front = showInFront();
    if (!front) return std::nullopt;
    const int p = sharedOwner();
    if (p < 0 || p >= kPlayerSlots || play_.game().isComputer(p) || elsewhere(p)) return std::nullopt;
    InputMessage m;
    m.kind = InputKind::ShowSkip;
    m.slot = p;
    if (event.type == SDL_KEYDOWN) {
        const SDL_Keycode k = event.key.keysym.sym;
        const bool enter = k == SDLK_SPACE || k == SDLK_RETURN || k == SDLK_KP_ENTER;
        if (!enter && k != SDLK_ESCAPE) return std::nullopt;
        if (event.key.keysym.mod & KMOD_ALT) return std::nullopt; // WM_SYSKEYDOWN: not the window's
        m.key = int32_t(k);
        m.repeat = event.key.repeat != 0;
    } else if (event.type == SDL_MOUSEBUTTONDOWN) {
        const bool right = front->show == SkipShow::Balance && event.button.button == SDL_BUTTON_RIGHT;
        if (event.button.button != SDL_BUTTON_LEFT && !right) return std::nullopt;
        m.button = event.button.button;
    } else {
        return std::nullopt;
    }
    m.x = int32_t(front->show);
    m.y = front->serial;
    pointOf(m);
    return m;
}

// A network game's window input as it would be shared, whoever owns it now (sharedInput).
std::optional<InputMessage> GameWindow::windowInput(const SDL_Event& event) {
    if ((!netHost_ && !netClient_) || screen_.title() || lobby_.isOpen() || recompMenu_.isOpen())
        return std::nullopt;
    if (quitAsked_ && !quitShared_) return std::nullopt; // this machine's own quit question
    if (screen_.ownQuestion().open()) return std::nullopt; // ... standing apart (round mp-net-parity13)
    // This machine's own windows: the title's MAIN, the lobby's question (recomp) and a quit
    // question of its own. The obstacle question (text 600, seg2:24A6) is the game's: shared
    // (round mp-net-parity12, tester's audit 5 F1: its Left / Right / Return did not reach the
    // others, whose window kept it open).
    const int front = screen_.messages().question() ? screen_.messages().frontText() : 0;
    if ((menu_.isOpen() && menu_.name() == "MAIN") || front == kRecompNoticeText
        || (front == 700 && !sharedQuestion()))
        return std::nullopt;
    if (screen_.announcement().active() || screen_.finish().active() || screen_.balance().active()
        || screen_.victory().active())
        return std::nullopt; // the host's shows (ShowState)
    InputMessage m;
    switch (event.type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        const SDL_Keycode k = event.key.keysym.sym;
        if (k == SDLK_F11 || k == SDLK_F12 || (k == SDLK_F8 && !screen_.options().isOpen())
            || (event.key.keysym.mod & KMOD_ALT))
            return std::nullopt;
        m.kind = event.type == SDL_KEYDOWN ? InputKind::KeyDown : InputKind::KeyUp;
        m.key = int32_t(k);
        m.mod = uint16_t(event.key.keysym.mod);
        m.repeat = event.key.repeat != 0;
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        m.kind = event.type == SDL_MOUSEBUTTONDOWN ? InputKind::ButtonDown : InputKind::ButtonUp;
        m.button = event.button.button;
        m.clicks = event.button.clicks;
        anchor(m, event.button.x, event.button.y);
        break;
    case SDL_MOUSEWHEEL:
        m.kind = InputKind::Wheel;
        m.x = event.wheel.x;
        m.y = event.wheel.y;
        break;
    case SDL_MOUSEMOTION:
        m.kind = InputKind::Motion;
        m.button = uint8_t(event.motion.state & kMotionButtons); // the five buttons' mask
        anchor(m, event.motion.x, event.motion.y);
        break;
    default:
        return std::nullopt;
    }
    return m;
}

// Protocol 13: a point relative to the window it is in (input_anchor.hpp), placed through the
// receiving window's own geometry (each machine may have its own resolution and widescreen).
// The window that takes the mouse now, in the order of the input (dispatchEvent: STAT first,
// then handleEvent's modal windows, handleGameDialog's dialogs, the map and the main window).
InputWindow GameWindow::inputWindow() {
    if (screen_.statement().isOpen() && !recompMenu_.isOpen() && !screen_.saveDialog().isOpen())
        return InputWindow::Statement; // handleStatementEvent
    if (screen_.film().active() || screen_.sight().isOpen()) return InputWindow::Canvas; // modal, a click anywhere
    if (screen_.mouseControl().isOpen()) return InputWindow::Cross; // MCTRL keeps the cursor (seg4:103B)
    if (screen_.carrying()) return InputWindow::Canvas;
    if (screen_.messages().open()) return InputWindow::Message; // a click closes it (seg6:54C0)
    if (menu_.isOpen()) return InputWindow::Menu;
    if (screen_.options().isOpen()) return InputWindow::Options; // drawn in the 4:3 stage (toStage)
    if (screen_.saveDialog().isOpen()) return InputWindow::Save;
    if (screen_.pictureShown() || screen_.slotActive(screen_.presentationNow())) return InputWindow::Canvas;
    if (screen_.overview().isOpen())
        return screen_.overview().mouse().isOpen() ? InputWindow::Cross : InputWindow::Overview;
    if (screen_.surroundings()) return InputWindow::Surroundings; // the map window's capture (seg6:3CB9)
    if (play_.game().phase() == Game::Phase::Risiko) return InputWindow::Risiko;
    if (screen_.invest().isOpen()) return InputWindow::Invest;
    if (screen_.nails().isOpen()) return InputWindow::Nails;
    if (screen_.flight().isOpen()) return InputWindow::Flight;
    if (screen_.selectPlayer().isOpen()) return InputWindow::SelectPlayer;
    if (cards_.isOpen()) return InputWindow::Cards;
    if (screen_.cardShop().isOpen()) return InputWindow::CardShop;
    if (screen_.estates().isOpen()) return InputWindow::Estates;
    return InputWindow::None;
}

// This machine's geometry of `window`: its rectangle and hit-test rectangles.
AnchorFrame GameWindow::anchorFrame(InputWindow window) {
    AnchorFrame f = screen_.anchorFrame();
    f.window = window;
    const auto rect = [](const SDL_Rect& r) { return ScreenRect{r.x, r.y, r.w, r.h}; };
    switch (window) {
    case InputWindow::None: break;
    case InputWindow::Canvas: f.frame = ScreenRect{0, 0, f.width, f.height}; break;
    case InputWindow::Cross:
        f.frame = rect(screen_.mouseControl().isOpen() || !screen_.overview().isOpen() ? screen_.mouseControl().box()
                                                                                : screen_.overview().mouse().box());
        break;
    case InputWindow::Message: f.frame = rect(screen_.messages().inputFrame()); break;
    case InputWindow::Menu: f.frame = rect(menu_.windowRect()); break;
    case InputWindow::Statement: f.frame = rect(screen_.statement().window()); break;
    case InputWindow::Risiko: f.frame = rect(screen_.risiko().inputFrame()); break;
    case InputWindow::Invest: f.frame = rect(screen_.invest().inputFrame()); break;
    case InputWindow::Nails: f.frame = rect(screen_.nails().inputFrame()); break;
    case InputWindow::Flight: f.frame = rect(screen_.flight().inputFrame()); break;
    case InputWindow::SelectPlayer:
        f.frame = rect(screen_.selectPlayer().inputFrame());
        for (const SDL_Rect& r : screen_.selectPlayer().inputControls()) f.controls.push_back(rect(r));
        break;
    case InputWindow::CardShop: f.frame = rect(screen_.cardShop().inputFrame()); break;
    case InputWindow::Cards: // the buttons over the canvas (seg3:0887); a click beside them does nothing
        f.frame = ScreenRect{0, 0, f.width, f.height};
        for (const SDL_Rect& r : cards_.buttonRects()) f.controls.push_back(rect(r));
        break;
    case InputWindow::Estates: f.frame = rect(screen_.estates().box()); break;
    case InputWindow::Options: f.frame = layout_.stage(); break;
    case InputWindow::Save: f.frame = rect(screen_.saveDialog().box()); break;
    case InputWindow::Overview: f.frame = rect(screen_.overview().inputFrame()); break;
    case InputWindow::Surroundings: // client coordinates against the view's size (seg6:1798)
        f.frame = ScreenRect{f.client.x, f.client.y, f.view.w, f.view.h};
        break;
    }
    return f;
}

void GameWindow::anchor(InputMessage& m, int x, int y) {
    const AnchoredPoint p = anchorPoint(anchorFrame(inputWindow()), x, y);
    m.anchor = p.anchor;
    m.window = p.window;
    m.control = uint8_t(p.control);
    m.x = p.x;
    m.y = p.y;
    m.base = uint16_t(p.base);
    m.w = uint16_t(p.w);
    m.h = uint16_t(p.h);
    if (options_.netTrace && (m.kind == InputKind::ButtonDown || m.kind == InputKind::ButtonUp))
        std::cerr << "TRACE input send canvas=" << x << "," << y << " window=" << int(m.window) << " anchor="
                  << int(m.anchor) << " control=" << int(m.control) << " at=" << m.x << "," << m.y << "\n";
}

InputMessage GameWindow::placed(InputMessage m) {
    if (m.kind == InputKind::Wheel || m.kind == InputKind::KeyDown || m.kind == InputKind::KeyUp
        || m.kind == InputKind::ShowSkip)
        return m;
    int x = 0, y = 0;
    const AnchoredPoint p{m.anchor, m.window, m.control, m.x, m.y, m.base, m.w, m.h};
    const AnchorFrame frame = anchorFrame(m.window);
    placePoint(frame, p, x, y);
    if (options_.netTrace && (m.kind == InputKind::ButtonDown || m.kind == InputKind::ButtonUp)) {
        // the point again from this machine's geometry: the same window and control it hit
        const AnchoredPoint back = anchorPoint(frame, x, y);
        std::cerr << "TRACE input " << (m.kind == InputKind::ButtonDown ? "down" : "up") << " window="
                  << int(m.window) << " anchor=" << int(m.anchor) << " control=" << int(m.control) << " at=" << m.x
                  << "," << m.y << " -> canvas=" << x << "," << y << " hit window=" << int(back.window)
                  << " anchor=" << int(back.anchor) << " control=" << back.control << " at=" << back.x << ","
                  << back.y << "\n";
    }
    m.anchor = InputAnchor::Canvas;
    m.x = x;
    m.y = y;
    return m;
}

// The player whose input the window takes now: STAT's, else seg1:00D2's (inputOwner).
int GameWindow::sharedOwner() {
    const bool statement = statementShown_ && screen_.statement().isOpen();
    return statement ? play_.game().statementPlayer() : inputOwner();
}

void GameWindow::pointOf(InputMessage& m) {
    const Game& g = play_.game();
    m.revision = netClient_ ? netClient_->mirrorRevision() : play_.host().revision();
    const int p = g.currentPlayer();
    m.field = p >= 0 ? screen_.shownField(p) : -1;
    m.moving = p >= 0 && screen_.vehicleMoving(p);
    const Notice* front = screen_.messages().open() ? screen_.messages().front() : nullptr;
    m.notice = front ? front->seq : -1;
    m.options = packSwitches(screen_.settings().value); // protocol 28: shown where his input opens OPTION
    m.fromHost = netHost_ != nullptr;
}

// The owner's window was at its point when it took the input (inputPointReached). The
// host's window leads the presentation and replays at once.
bool GameWindow::pointReached(const InputMessage& m) {
    InputMessage here;
    pointOf(here);
    return inputPointReached(m, here);
}

bool GameWindow::takeReplay(const InputMessage& m) {
    if (m.kind == InputKind::ShowSkip || pointReached(m)) { // a ShowSkip does nothing at a client
        replayInput(m);
        return true;
    }
    heldReplay_ = m; // the host's later messages wait behind it (NetClientSession::release)
    return false;
}

// A held input waits while this window's drive still goes on (it gets there). Once it
// stands without having reached the owner's point, it catches up with the host's state: the
// vehicles are put where the game has them and the messages the owner had already closed
// (before his front one, or all when he showed none at that revision) are taken away. The
// input is replayed on the owner's point; a point still not reached after that is reported on
// stderr (a bug to fix), the host's whole state is asked for again and the input is replayed
// on the state caught up with: the stream is never held for good (tester, round
// mp-net-hotseat3: a held stream also held the host's Pending, which waited for this window).
void GameWindow::updateHeldReplay() {
    if (!heldReplay_ || !netClient_) return;
    if (!pointReached(*heldReplay_)) {
        InputMessage here;
        pointOf(here);
        if (here.moving || here.revision < heldReplay_->revision) return; // its drive / the state comes
        std::cerr << "Netzwerkspiel: Darstellung holt den Stand des Hosts ein (Feld " << here.field << " statt "
                  << heldReplay_->field << ", Meldung " << here.notice << " statt " << heldReplay_->notice << ")\n";
        screen_.snapVehicles();
        while (screen_.messages().open() && screen_.messages().front()
               && (heldReplay_->notice < 0 || screen_.messages().front()->seq < heldReplay_->notice))
            screen_.messages().dismiss();
        screen_.advanceVehicles(screen_.presentationNow());
        if (!pointReached(*heldReplay_)) {
            std::cerr << "Netzwerkspiel: FEHLER Darstellungspunkt nach dem Einholen nicht erreicht; "
                         "Stand des Hosts neu angefordert\n";
            netClient_->requestSnapshot();
        }
    }
    const InputMessage m = *heldReplay_;
    heldReplay_.reset();
    replayInput(m);
    netClient_->release();
}

void GameWindow::replayInput(const InputMessage& m) {
    if (netHost_ && m.slot != sharedOwner()) return; // not the owner's now: dropped (seg1:00D2)
    if (m.kind == InputKind::Options) { // protocol 28: his options opened again (his recomp menu)
        ownerBusy_ = true; // its InputDone comes as for any input
        if (screen_.options().isOpen() && ownerWindows_.viewing()) {
            Settings shown = screen_.settings();
            shown.value = unpackSwitches(m.options);
            screen_.options().open(shown);
        }
        return;
    }
    if (m.kind == InputKind::SaveLabels) { // protocol 28: the host's slot labels (no InputDone)
        if (screen_.saveDialog().isOpen()) screen_.saveDialog().showLabels(m.texts, unsigned(m.key));
        return;
    }
    if (m.kind == InputKind::ShowSkip) { // protocol 30: the owner's key or click on a show
        ownerBusy_ = true; // its InputDone comes as for any input
        if (!netHost_) return; // a client: the host's ShowState ends or advances its show
        const std::optional<ShownShow> front = showInFront();
        const bool applies = front && showSkipApplies(m.x, m.y, int32_t(front->show), true, front->serial);
        if (options_.netTrace)
            std::cerr << "TRACE showskip slot=" << m.slot << " show=" << m.x << " serial=" << m.y << " key=" << m.key
                      << " button=" << int(m.button) << (applies ? " taken" : " passed") << "\n";
        if (!applies) return; // the show has passed here: the key reaches no other window
    }
    if (m.kind == InputKind::PostedClose) { // protocol 26: the owner's settled forced sale
        replaySlot_ = m.slot;
        replaying_ = true;
        ownerBusy_ = true; // its InputDone comes as for any input
        postForcedClose();
        replaying_ = false;
        replaySlot_ = -1;
        return;
    }
    const SDL_Event e = eventOf(placed(m), replayMouse_);
    const bool menuWasOpen = recompMenu_.isOpen();
    replaySlot_ = m.slot;
    replayOptions_ = m.options;
    replayFromHost_ = m.fromHost;
    replaying_ = true;
    ownerBusy_ = true;
    if (!handleStatementEvent(e)) handleEvent(e);
    replaying_ = false;
    replaySlot_ = -1;
    // The owner's Escape that opened his recomp menu (where rally.exe does nothing) is his.
    // His main menu MAIN1 stays open here (protocol 28, owner_windows.hpp).
    if (!menuWasOpen && recompMenu_.isOpen()) recompMenu_.menu().close();
    if (m.kind == InputKind::KeyUp && SDL_Keycode(m.key) == heldArrow_) heldArrow_ = SDLK_UNKNOWN;
}

void GameWindow::ownerInputDone(uint64_t revision) {
    ownerBusy_ = false;
    ownerAwait_ = std::max(ownerAwait_, revision);
    forcedClosed_.ownerDone(revision); // a refused EndTurn of the owner's forced sale shows then
    investClosed_.ownerDone(revision); // likewise his refused Invest / decline
}

void GameWindow::followPredictedClose(PredictedClose& guard, bool stands) {
    const Game& g = play_.game();
    const uint64_t revision = netClient_ ? netClient_->mirrorRevision() : play_.input().authority().revision();
    const auto own = netClient_ && guard.command() ? netClient_->result(guard.command()) : std::optional<CommandResult>{};
    guard.update(stands, g.turnSerial(), revision, own.has_value(), own && own->accepted && own->ruleResult);
}

bool GameWindow::awaitingOwner() const {
    if (ownerBusy_) return true;
    return netClient_ && netClient_->mirrorRevision() < ownerAwait_;
}

} // namespace dtvr
