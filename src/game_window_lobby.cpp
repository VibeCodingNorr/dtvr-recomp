// SPDX-License-Identifier: GPL-3.0-only
// The network lobby in the game window (recomp, stage B3; game_window.hpp): opened from the
// recomp menu's network page, modal while open, and the start of a network game.
#include "game_window.hpp"

#include "ne_strings.hpp"
#include "player_lobby.hpp"

#include <iostream>

namespace dtvr {

bool GameWindow::lobbyEnglish() const { return recompMenu_.menu().manualLanguage() == ManualLanguage::English; }

std::array<std::string, kPlayerSlots> GameWindow::driverNames() const {
    std::array<std::string, kPlayerSlots> names;
    for (int p = 0; p < kPlayerSlots; ++p) {
        const auto it = screen_.texts().find(kDriverNameText + p); // texts 120-127
        names[size_t(p)] = it != screen_.texts().end() ? it->second : play_.game().playerName(p);
    }
    return names;
}

HelloMessage GameWindow::lobbyHello() const {
    const std::string& name = lobby_.screen().name();
    return ProtocolCodec::hello(play_.board(), towns_, play_.game().edition(), name.empty() ? driverNames()[0] : name);
}

void GameWindow::openLobby(bool hostGame) {
    heldArrow_ = SDLK_UNKNOWN;
    menu_.close();
    if (!hostGame) {
        lobby_.openJoin(lobbyEnglish());
        if (lobby_.screen().name().empty()) lobby_.screen().setName(driverNames()[0]);
        return;
    }
    std::string error;
    if (!lobby_.openHost(options_.netPort, lobbyHello(), play_.board(), towns_, driverNames(), lobbyEnglish(), error, true,
                         options_.netPort))
        std::cerr << "Netzwerkspiel: " << error << "\n";
}

void GameWindow::handleLobbyEvent(const SDL_Event& event) {
    const LobbyScreen::Result r = lobby_.handle(event, SDL_GetTicks());
    if (options_.netTrace && event.type == SDL_KEYDOWN && lobby_.screen().mode() == LobbyScreen::Mode::Paused)
        std::cerr << "TRACE pause key=" << SDL_GetKeyName(event.key.keysym.sym) << " focus=" << lobby_.screen().focus()
                  << " result=" << int(r.kind) << "\n"; // developer aid: what the pause window took
    if (const int fx = r.kind == LobbyScreen::Result::Kind::None ? -1 : 2; fx >= 0) sound_.play(2, fx); // Plopp02
    switch (r.kind) {
    case LobbyScreen::Result::Kind::None: break;
    case LobbyScreen::Result::Kind::Close:
        lobby_.close();
        SDL_StopTextInput();
        if (setupHost_) { closeSetupHost(); break; } // PLAYER's Stop, said Yes (recomp)
        break;
    case LobbyScreen::Result::Kind::Connect: {
        std::string error;
        if (!joinGame(r.address, r.port, 0, error, true))
            lobby_.screen().note(error);
        break;
    }
    case LobbyScreen::Result::Kind::Start: // over a running game only after a Yes
        if (gameRunning_ && !screen_.title()) lobby_.screen().openConfirm(LobbyScreen::Confirm::StartOverGame);
        else startNetworkGame();
        break;
    case LobbyScreen::Result::Kind::StartConfirmed: startNetworkGame(); break;
    case LobbyScreen::Result::Kind::Keyboard: // the on-screen keyboard for the name (recomp)
        lobbyKeyboard_ = true;
        keyboard_.open(-1, lobby_.screen().name(), kPlayerNameMax);
        keyboard_.setHelp(keyboardHelp(screen_.settings().pad));
        break;
    case LobbyScreen::Result::Kind::NameChanged: break;
    case LobbyScreen::Result::Kind::GiveComputer:
    case LobbyScreen::Result::Kind::GiveHost: answerPause(r); break;
    }
}

void GameWindow::updateLobby() {
    if (netHost_ || netClient_) return; // the game's session reads the connections now
    lobby_.update(SDL_GetTicks());
    if (LobbyHost* host = lobby_.host(); host && !setupHost_) host->takeEvents(); // only PLAYER shows them
    // Protocol 32: the credential stored before PLAYER handles the start.
    if (LobbyClient* client = lobby_.client()) storeCredential(*client);
    updateSetupHost();   // PLAYER as the host's lobby (recomp)
    updateSetupClient(); // PLAYER as the joiner's window (recomp)
    updateJoinDialog();  // the join dialog's LAN games (recomp)
    if (LobbyClient* client = lobby_.client(); client && client->state() == LobbyClient::State::Started)
        startClientSession(*client);
}

// The host starts: a new game with the lobby's slots ([Player] P0..P7: open, human,
// computer), the network players' slots handed to their clients in the authority. Their
// windows and commands over the network are stage B4.
void GameWindow::startNetworkGame() {
    LobbyHost* host = lobby_.host();
    if (!host || !host->canStart()) return;
    // PLAYER as the lobby (recomp): its fields name the drivers and its extra switch is kept
    // in [Extensions] as PLAYER's Start does; the lobby window: the drivers' texts 120-127.
    const bool player = setupHost_ && screen_.setup().isOpen();
    const std::array<std::string, kPlayerSlots> names =
        player_lobby::gameNames(*host, player ? screen_.setup().names() : driverNames());
    if (host->resumed()) { // recomp: the loaded game goes on; its waiting slots as the host placed them
        Game& g = play_.game();
        for (int s = 0; s < kPlayerSlots; ++s)
            if (!host->savedSeat(s).empty()) g.setComputer(s, host->slots()[size_t(s)].kind == LobbySlotKind::Computer);
        g.setPlayerNames(names);
    } else {
        if (player && screen_.setup().extraCards() != screen_.settings().computerExtraCards) {
            Settings s = screen_.settings();
            s.computerExtraCards = screen_.setup().extraCards();
            screen_.applySettings(s);
        }
        std::string error;
        if (!play_.newGame(host->statuses(), names, error, 0, true)) { // true: no name codes (recomp)
            lobby_.screen().note(error);
            return;
        }
        play_.host().setComputerExtraCards(screen_.settings().computerExtraCards); // as TEMP's start
    }
    host->start();
    menu_.close();
    screen_.setup().close();
    setupHost_ = false;
    // No question or message of the lobby outlives the start (not only by the modal window).
    screen_.messages().withdraw([](const Notice& n) { return n.text == kRecompNoticeText; });
    lobbyDialogs_.answered();
    lobbyDialogs_.removeAnswered();
    host->takeEvents();
    shows_ = ShowState{}; // the presentations are counted from here (recomp)
    const bool resumed = host->resumed();
    startGame(!resumed); // a reopened game goes on without the start's announcement
    for (int s = 0; s < kPlayerSlots; ++s) // after startGame: it rebuilds the slot table
        if (host->slots()[size_t(s)].kind == LobbySlotKind::Remote) play_.host().assignRemote(s, host->slots()[size_t(s)].peer);
    std::array<std::string, kPlayerSlots> seats; // recomp: saved with the game (format 10)
    for (int s = 0; s < kPlayerSlots; ++s)
        if (host->slots()[size_t(s)].kind == LobbySlotKind::Remote) seats[size_t(s)] = host->slots()[size_t(s)].name;
    play_.game().setNetworkSeats(seats);
    startHostSession(*host);
    lobby_.screen().close(); // the network side stays for the game (B4)
}

} // namespace dtvr
