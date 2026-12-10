// SPDX-License-Identifier: GPL-3.0-only
// The player setup PLAYER in the game window (seg1:0A60; game_window.hpp) with two RECOMP
// ADDITIONS (user decision 2026-12-02, docs/architecture.md "Stand B3"): the new-game
// choice before it (src/new_game_choice.hpp) and PLAYER as the host's network lobby
// (src/player_lobby.hpp) and as the joiner's window after the join dialog (src/join_view.hpp). Without a network game PLAYER behaves as before.
#include "game_window.hpp"

#include "new_game_choice.hpp"

#include <iostream>

namespace dtvr {

namespace {

// Notice::variant of the lobby's own questions; a joiner's question carries his peer (> 0).
constexpr int kCloseQuestion = -1; // "Netzwerkspiel schließen?"
constexpr int kStartQuestion = -2; // a game runs: end it for the network game?
constexpr int kRemoveBase = -1000; // kRemoveBase - peer: remove that network player?
constexpr int kResumeQuestion = -3; // a loaded save of a network game: host it as one?

} // namespace

void GameWindow::openPlayerSetup() { // seg4:0DA9(0) -> PLAYER (seg1:02BD)
    std::array<uint8_t, kPlayerSlots> status{};
    std::array<std::string, kPlayerSlots> names;
    for (int p = 0; p < kPlayerSlots; ++p) { // seg1:02CE ff.: [Player] P0-P7
        status[size_t(p)] = uint8_t(screen_.settings().players[size_t(p)]);
        names[size_t(p)] = play_.game().playerName(p);
    }
    screen_.setup().open(status, names);
    screen_.setup().setExtraCards(screen_.settings().computerExtraCards);
}

// Recomp: the choice's levels in the title's menu window, our own items.
void GameWindow::openNewGameChoice(bool multiplayer) {
    menu_.open(multiplayer ? new_game_choice::kMultiName : new_game_choice::kFirstName,
               new_game_choice::items(multiplayer, lobbyEnglish()));
}

bool GameWindow::newGameChoice(int id) {
    using A = new_game_choice::Action;
    switch (new_game_choice::choose(id)) {
    case A::None: return false;
    case A::Single: openPlayerSetup(); break; // rally.exe's 1020
    case A::ShowMulti: openNewGameChoice(true); break;
    case A::ShowFirst: openNewGameChoice(false); break;
    case A::Host: openSetupHost(); break;
    case A::Join: openSetupClient(); break;
    case A::Title: openTitle(); break;
    }
    return true;
}

// Escape / Backspace in the choice (MenuView alone would open the recomp menu on the first
// level): the first level goes back to the title, the second to the first.
bool GameWindow::newGameChoiceEscape(const SDL_Event& event) {
    if (event.type != SDL_KEYDOWN || event.key.repeat || !new_game_choice::isChoice(menu_.name())) return false;
    const SDL_Keycode key = event.key.keysym.sym;
    if (key != SDLK_ESCAPE && key != SDLK_BACKSPACE) return false;
    const new_game_choice::Action a = new_game_choice::escape(menu_.name());
    sound_.play(2, 2); // Plopp02 as MENU's chosen item (seg5:543D)
    menu_.close();
    if (a == new_game_choice::Action::Title) openTitle();
    else openNewGameChoice(false);
    return true;
}

void GameWindow::handleSetupEvent(const SDL_Event& event) {
    SetupView& setup = screen_.setup();
    const bool hostMode = setup.hostMode();
    const SetupView::Result r = setup.handle(event);
    if (const int fx = setup.takeSound(); fx >= 0) sound_.play(2, fx);
    if (setup.clientMode()) { handleSetupClient(r); return; }
    if (hostMode) { // recomp: PLAYER as the host's lobby
        LobbyHost* host = lobby_.host();
        switch (r) {
        case SetupView::Result::HostDriver:
            if (!host) break;
            // A network player's driver asks whether he is to be removed (user decision
            // 2026-12-02); the others cycle.
            if (const auto q = lobbyDialogs_.removeQuestion(*host, setup.resultSlot(), lobbyEnglish())) {
                player_lobby::LobbyDialog d = *q;
                d.peer = kRemoveBase - q->peer; // the question's variant
                pushLobbyDialog(d);
            } else {
                player_lobby::cycle(*host, setup.resultSlot());
            }
            break;
        case SetupView::Result::SeatRequest: break;
        case SetupView::Result::Start: // over a running game only after a Yes in the message window
            if (gameRunning_ && !screen_.title())
                pushLobbyDialog({true, kStartQuestion,
                                 lobbyEnglish() ? "End the running game and start the network game?"
                                                : "Laufendes Spiel beenden und das Netzspiel starten?"});
            else startNetworkGame();
            break;
        case SetupView::Result::Cancel: // with connections only after a Yes in the message window
            if (host && !host->peers().empty()) {
                const bool english = lobbyEnglish();
                player_lobby::LobbyDialog close{true, kCloseQuestion,
                                  english ? "Close the network game? Every connection ends."
                                          : "Netzwerkspiel schließen? Alle Verbindungen enden."};
                pushLobbyDialog(close);
            } else {
                closeSetupHost();
            }
            break;
        case SetupView::Result::None: break;
        }
        updateSetupHost();
        return;
    }
    if (r == SetupView::Result::Start || r == SetupView::Result::Cancel) {
        // seg1:041E: after PLAYER closes, its slots go to [Player] P0-P7, also when cancelled.
        Settings s = screen_.settings();
        for (int p = 0; p < kPlayerSlots; ++p) s.players[size_t(p)] = setup.status()[size_t(p)];
        screen_.applySettings(s);
    }
    if (r == SetupView::Result::Start) {
        pendingStatus_ = setup.status();
        pendingNames_ = setup.names();
        // The extension's switch is kept in [Extensions] like the original's profile values.
        if (setup.extraCards() != screen_.settings().computerExtraCards) {
            Settings s = screen_.settings();
            s.computerExtraCards = setup.extraCards();
            screen_.applySettings(s);
        }
        setup.close();
        screen_.stages().open(screen_.settings().rounds); // seg4:0E54: TEMP, not in the demo
    } else if (r == SetupView::Result::Cancel) {
        setup.close();
        openTitle();
    }
}

// Recomp: PLAYER with the drivers of [Player] P0-P7 as the host's slots and a LobbyHost
// on the default port; the lobby window stays closed, PLAYER shows the lobby.
void GameWindow::openSetupHost() {
    openPlayerSetup();
    std::string error;
    SetupView& setup = screen_.setup();
    if (!lobby_.openHost(options_.netPort, lobbyHello(), play_.board(), towns_, setup.names(), lobbyEnglish(), error,
                         false, options_.netPort)) {
        setup.close();
        std::cerr << "Netzwerkspiel: " << error << "\n";
        NoticeArg text;
        text.text = (lobbyEnglish() ? "Network game: " : "Netzwerkspiel: ") + error;
        screen_.messages().push(Notice{kRecompNoticeText, {text}});
        openNewGameChoice(true);
        return;
    }
    player_lobby::seat(*lobby_.host(), setup.status());
    setupHost_ = true;
    updateSetupHost();
}

void GameWindow::updateSetupHost() {
    if (!setupHost_) return;
    SetupView& setup = screen_.setup();
    LobbyHost* host = lobby_.host();
    // PLAYER closed, the game started, or the recomp menu's own lobby replaced the host:
    // PLAYER is PLAYER again.
    if (!setup.isOpen() || !host || host->started() || lobby_.screen().mode() == LobbyScreen::Mode::Host) {
        setupHost_ = false;
        setup.leaveHost();
        return;
    }
    player_lobby::syncNames(*host, setup.names());
    setup.setHostView(player_lobby::view(*host, lobbyEnglish()));
    // The lobby's messages and its questions, one joiner after another in join order.
    for (const player_lobby::LobbyDialog& d : player_lobby::LobbyDialogs::hostEvents(host->takeEvents())) pushLobbyDialog(d);
    if (lobbyDialogs_.askedGone(*host)) { // he left while asked: his question closes
        const int peer = lobbyDialogs_.asked();
        screen_.messages().withdraw([peer](const Notice& n) {
            return n.text == kRecompNoticeText && n.buttons == 4 && n.variant == peer;
        });
        lobbyDialogs_.answered();
    }
    if (lobbyDialogs_.removeGone(*host)) { // he left while the host was asked: no question
        const int variant = kRemoveBase - lobbyDialogs_.removing();
        screen_.messages().withdraw([variant](const Notice& n) {
            return n.text == kRecompNoticeText && n.buttons == 4 && n.variant == variant;
        });
        lobbyDialogs_.removeAnswered();
    }
    if (const auto q = lobbyDialogs_.nextQuestion(*host, lobbyEnglish())) pushLobbyDialog(*q);
}

// Recomp: a lobby dialog in the game's message window INFO (seg6:51EA): a question with Ja /
// Nein (buttons 4, MB_YESNO, as the quit question seg4:0EDF) or a message without buttons;
// keys, clicks, the pad and the Plopp02 of its closing as there (seg6:579F, 54BB, 5627).
void GameWindow::pushLobbyDialog(const player_lobby::LobbyDialog& dialog) {
    NoticeArg text;
    text.text = dialog.text;
    Notice n{kRecompNoticeText, {text}};
    if (dialog.drago) n.picture = Notice::Picture::Drago; // bmp/<n>/qp.bmp (seg2:BAB5)
    if (dialog.question) {
        n.buttons = 4;
        n.variant = dialog.peer;
    }
    screen_.messages().push(n);
}

// Recomp (user decision 2026-12-02): a save of a network game, loaded by Spiel laden (1021)
// or Spiel fortsetzen (1022), asks in the message window whether the host reopens it as a
// network game; other saves start as before.
void GameWindow::startLoaded() {
    if (!play_.game().hasNetworkSeats()) {
        startGame();
        return;
    }
    player_lobby::LobbyDialog ask{true, kResumeQuestion,
                                  lobbyEnglish() ? "Host as a network game?" : "Als Netzwerkspiel eröffnen?"};
    pushLobbyDialog(ask);
}

// Recomp: PLAYER as the host's lobby for the loaded game: its slots as saved, the network
// players' slots waiting for them (LobbyHost::resume).
void GameWindow::openSetupHostResume() {
    const Game& g = play_.game();
    std::array<uint8_t, kPlayerSlots> status{};
    std::array<std::string, kPlayerSlots> names;
    for (int p = 0; p < kPlayerSlots; ++p) {
        status[size_t(p)] = g.players()[size_t(p)].status;
        names[size_t(p)] = g.playerName(p);
    }
    menu_.close();
    screen_.setup().open(status, names);
    screen_.setup().setExtraCards(g.computerExtraCards()); // the save's rule; not changed here
    std::string error;
    if (!lobby_.openHost(options_.netPort, lobbyHello(), play_.board(), towns_, screen_.setup().names(), lobbyEnglish(),
                         error, false, options_.netPort)) {
        screen_.setup().close();
        pushLobbyDialog(player_lobby::LobbyDialogs::notice((lobbyEnglish() ? "Network game: " : "Netzwerkspiel: ") + error));
        openTitle();
        return;
    }
    lobby_.host()->resume(status, g.networkSeats());
    setupHost_ = true;
    updateSetupHost();
}

void GameWindow::answerLobbyQuestion(int variant, bool yes) {
    if (variant == kResumeQuestion) { // Ja: the host's lobby for it; Nein: on locally as before
        if (yes) {
            openSetupHostResume();
        } else { // a local game from now on: its later saves carry no network players
            play_.game().setNetworkSeats({});
            startGame();
        }
        return;
    }
    if (variant == kCloseQuestion) {
        if (yes && setupHost_) closeSetupHost();
        return;
    }
    if (variant == kStartQuestion) {
        if (yes && setupHost_) startNetworkGame();
        return;
    }
    if (variant <= kRemoveBase) { // Ja: the joiner is removed, his driver is off
        LobbyHost* host = lobby_.host();
        if (yes && host && setupHost_)
            host->removePeer(kRemoveBase - variant, player_lobby::LobbyDialogs::removedReason(lobbyEnglish()),
                             SDL_GetTicks());
        lobbyDialogs_.removeAnswered();
        updateSetupHost();
        return;
    }
    LobbyHost* host = lobby_.host();
    if (variant > 0 && variant == lobbyDialogs_.asked()) {
        if (host && host->approve(variant, yes, SDL_GetTicks()) && yes) // Ja: annehmen, Nein: ablehnen
            player_lobby::seatAccepted(*host, variant); // the first driver that is off is his
        lobbyDialogs_.answered();
    }
    updateSetupHost();
}

void GameWindow::dropLobbyQuestions() {
    screen_.messages().withdraw([](const Notice& n) { return n.text == kRecompNoticeText && n.buttons == 4; });
    lobbyDialogs_.answered();
    lobbyDialogs_.removeAnswered();
}

void GameWindow::closeSetupHost() {
    dropLobbyQuestions();
    setupHost_ = false;
    lobby_.close();
    screen_.setup().close();
    openTitle(); // as PLAYER's cancel
}

// Recomp: the join dialog (src/join_view.hpp, in the save dialog's scheme); the last
// address, port and name come back.
void GameWindow::openSetupClient() {
    lobby_.close();
    const std::string& name = lobby_.screen().name();
    screen_.joinDialog().open(lobby_.lastAddress(), lastPort_ ? lastPort_ : options_.netPort,
                              name.empty() ? driverNames()[0] : name, lobbyEnglish());
    std::string error; // the LAN game browser (src/lan_discovery.hpp), while the dialog is open
    lanBrowser_ = LanBrowser::open(lobbyHello(), lobbyEnglish(), error, options_.netPort);
    lanError_ = lanBrowser_ ? std::string() : error;
    updateJoinDialog();
}

// Recomp: the games found on the LAN as the dialog's first rows (at most four), refreshed
// every frame from the browser's answers; the note while there are none.
void GameWindow::updateJoinDialog() {
    JoinView& join = screen_.joinDialog();
    if (!join.isOpen()) {
        lanBrowser_.reset();
        return;
    }
    const bool english = lobbyEnglish();
    std::vector<JoinGameRow> rows;
    std::string note;
    if (lanBrowser_) {
        lanBrowser_->update(SDL_GetTicks());
        for (const LanGame& g : lanBrowser_->games(kJoinGamesShown))
            rows.push_back({g.address + ":" + std::to_string(g.answer.tcpPort), g.label(english), g.address,
                            g.answer.tcpPort, g.selectable(), g.answer.session});
        note = !lanBrowser_->searched() ? (english ? "Searching the network for games ..." : "Suche Spiele im Netzwerk ...")
               : english ? "No game found on the network (UDP port " + std::to_string(options_.netPort) + ")."
                         : "Kein Spiel im Netzwerk gefunden (UDP-Port " + std::to_string(options_.netPort) + ").";
    } else {
        note = (english ? "No network search: " : "Keine Suche im Netzwerk: ") + lanError_;
    }
    join.form().setGames(std::move(rows), note);
}

void GameWindow::handleJoinEvent(const SDL_Event& event) {
    JoinView& join = screen_.joinDialog();
    int fx = -1;
    const JoinForm::Result r = join.handle(event, fx);
    if (fx >= 0) sound_.play(2, fx);
    if (r == JoinForm::Result::Cancel) { // Nein / Escape: back to the choice's second level
        join.close();
        lanBrowser_.reset();
        openNewGameChoice(true);
        return;
    }
    std::string address, error;
    uint16_t port = kDefaultPort;
    uint64_t session = 0; // a running game's (protocol 32): the stored credential for it
    if (r == JoinForm::Result::ConnectGame) { // Ok on a game found on the LAN
        const JoinGameRow* game = join.form().focusedGame();
        if (!game) return;
        address = game->address;
        port = game->port;
        session = game->session;
    } else if (r == JoinForm::Result::Connect) { // Ok on the fields
        if (!join.form().target(address, port, error, lobbyEnglish())) {
            pushLobbyDialog(player_lobby::LobbyDialogs::notice(error));
            return;
        }
        lobby_.setLastAddress(join.form().field(JoinForm::kAddress));
        lastPort_ = port;
    } else {
        return;
    }
    lobby_.screen().setName(join.form().field(JoinForm::kName)); // the Hello's name (lobbyHello)
    ++clientSerial_; // a new connection: its end is told once
    if (!lobby_.connect(address, port, joinHello(address, port, session), play_.board(), towns_, error, false)) {
        pushLobbyDialog(player_lobby::LobbyDialogs::notice((lobbyEnglish() ? "No connection: " : "Keine Verbindung: ")
                                                           + error));
        return;
    }
    join.close(); // PLAYER shows the host's assignment from here
    lanBrowser_.reset();
    openPlayerSetup();
    setupClient_ = true;
    updateSetupClient();
}

void GameWindow::handleSetupClient(SetupView::Result r) {
    if (r == SetupView::Result::SeatRequest) { // recomp: his own driver, the host decides
        if (LobbyClient* client = lobby_.client()) client->requestSeat(screen_.setup().resultSlot());
        return;
    }
    if (r != SetupView::Result::Cancel) return; // the host starts
    lobby_.close(); // Stop / Escape: the connection ends, back to the choice
    screen_.setup().close();
    setupClient_ = false;
    openNewGameChoice(true);
}

void GameWindow::updateSetupClient() {
    if (!setupClient_) return;
    if (!screen_.setup().isOpen()) { setupClient_ = false; return; }
    screen_.setup().setClientView(player_lobby::clientView(lobby_.client(), lobbyEnglish()));
    // Refused, closed by the host or lost: a message with the reason, once per connection,
    // and the join dialog again.
    if (const auto end = lobbyDialogs_.clientEnd(lobby_.client(), clientSerial_, lobbyEnglish())) {
        pushLobbyDialog(*end);
        screen_.setup().close();
        setupClient_ = false;
        openSetupClient();
    }
}

} // namespace dtvr
