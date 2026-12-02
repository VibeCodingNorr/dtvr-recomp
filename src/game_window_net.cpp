// SPDX-License-Identifier: GPL-3.0-only
// The running network game in the game window (recomp, stage B4b; game_window.hpp): the
// host's session and pause question, the client's mirror window.
#include "game_window.hpp"

#include <iostream>

namespace dtvr {

bool GameWindow::elsewhere(int slot) const {
    // A computer, or in a network client's window another player's slot: its input is
    // not this window's (like a human's input on a computer's turn, seg1:00D2), its
    // dialogs are not opened here and its messages close by themselves.
    if (play_.game().isComputer(slot)) return true;
    if (remoteSlot_ >= 0) return slot != remoteSlot_; // a client: every slot but its own
    return netHost_ && slot >= 0 && slot < kPlayerSlots // the host: a network player's slot
           && play_.host().control(slot).controller == Controller::RemoteHuman;
}

void GameWindow::startHostSession(LobbyHost& host) {
    std::vector<std::pair<int, int>> seats;
    for (int s = 0; s < kPlayerSlots; ++s)
        if (host.slots()[size_t(s)].kind == LobbySlotKind::Remote) seats.emplace_back(host.slots()[size_t(s)].peer, s);
    play_.hostClock().setPolicy(AckPolicy::Network); // wait for a network player's view
    play_.host().setNetworkGame(true); // no takeover, no Mitspieler, the start's rules (recomp)
    std::array<bool, kPlayerSlots> automatic{};
    for (const auto& seat : seats) automatic[size_t(seat.second)] = true;
    screen_.setAutomaticSlots(automatic);
    netHost_ = std::make_unique<NetHostSession>(host.transport(), play_.host(), play_.hostClock(), play_.game(),
                                                play_.board(), towns_, std::move(seats));
    netHost_->setEnglish(lobbyEnglish());
}

void GameWindow::startClientSession(LobbyClient& client) {
    int slot = -1;
    for (int s = 0; s < kPlayerSlots; ++s)
        if (client.lobby().slots[size_t(s)].kind == LobbySlotKind::Remote && client.lobby().slots[size_t(s)].peer == client.peer())
            slot = s;
    if (slot < 0) return; // not seated: nothing to play (spectators come later)
    netClient_ = std::make_unique<NetClientSession>(client.transport(), client.peer(), slot, play_.board(), towns_);
    netClient_->setMirror(&play_.game());
    remoteSlot_ = slot;
    play_.input().setRemote([this](CommandKind kind, int a, int b) { if (netClient_) netClient_->submit(kind, a, b); }, slot);
    play_.hostClock().setPolicy(AckPolicy::Mirror);
    play_.hostClock().setMirrorHook([this](const ClockStep& step) { if (netClient_) netClient_->proposed(step.kind); });
    screen_.setHiddenHands(slot);
    std::array<bool, kPlayerSlots> automatic{};
    automatic.fill(true);
    automatic[size_t(slot)] = false; // only the own slot machine waits for this window's keys
    screen_.setAutomaticSlots(automatic);
    netClient_->requestSnapshot(); // the lobby read the stream until now
    lobby_.screen().close();
    screen_.setup().close(); // PLAYER as the joiner's window (recomp)
    setupClient_ = false;
    menu_.close();
    startGame(true);
}

void GameWindow::updateNet() {
    if (netHost_) {
        netHost_->update();
        for (const std::string& n : netHost_->takeNotes()) std::cout << n << "\n";
        if (netHost_->paused() && !lobby_.isOpen()) {
            const int slot = *netHost_->lostSlots().begin();
            lobby_.screen().openPause(slot, play_.game().playerName(slot));
        }
    }
    if (netClient_) {
        netClient_->update();
        if (netClient_->lost()) {
            std::cerr << "Netzwerkspiel: " << netClient_->reason() << "\n";
            openTitle(); // ends the network game (endNetworkGame)
        }
    }
}

// The network game ends (recomp): the client's connection is gone, or host or client left
// for the title (MAIN1's Neues Spiel, 1060). Nothing of the session survives, so a game
// loaded or started afterwards is a local game and never reaches the other machines.
void GameWindow::endNetworkGame() {
    if (!netHost_ && !netClient_) return;
    netHost_.reset();
    netClient_.reset();
    play_.input().setRemote({}, -1);
    play_.hostClock().setPolicy(AckPolicy::Local);
    play_.hostClock().setMirrorHook({});
    play_.host().setNetworkGame(false);
    remoteSlot_ = -1;
    screen_.setHiddenHands(-1);
    screen_.setAutomaticSlots({});
    lobby_.close();
}

void GameWindow::answerPause(const LobbyScreen::Result& r) {
    if (!netHost_) return;
    const bool done = r.kind == LobbyScreen::Result::Kind::GiveComputer ? netHost_->giveToComputer(r.slot)
                                                                       : netHost_->giveToHost(r.slot);
    if (done) {
        if (r.kind == LobbyScreen::Result::Kind::GiveHost) { // the host's keys drive that slot now
            std::array<bool, kPlayerSlots> automatic{};
            for (int s = 0; s < kPlayerSlots; ++s)
                automatic[size_t(s)] = play_.host().control(s).controller == Controller::RemoteHuman;
            screen_.setAutomaticSlots(automatic);
        }
        lobby_.screen().close();
        return;
    }
    lobby_.screen().note(lobbyEnglish() ? "Not now: a computer takes over at the start of a turn."
                                        : "Jetzt nicht: ein Computer übernimmt am Anfang eines Zuges.");
}

} // namespace dtvr
