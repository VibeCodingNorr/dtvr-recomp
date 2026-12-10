// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (protocol 32; user decision 2026-12-09; docs/architecture.md "Network game:
// rejoining after a lost connection"): a network player whose connection was lost joins the
// running game again and takes his driver back. No rule of rally.exe is involved.
#include "game_window.hpp"

#include "rejoin_store.hpp"

#include <ctime>
#include <iostream>

namespace dtvr {

bool GameWindow::joinGame(const std::string& address, uint16_t port, uint64_t session, std::string& error,
                          bool window) {
    if (!lobby_.connect(address, port, lobbyHello(), play_.board(), towns_, error, window)) return false;
    const RejoinStore store;
    // A LAN game names its session; a typed address finds the newest record for it. Only a
    // running game's challenge is answered, with a proof (rejoin.hpp), never the token.
    const std::optional<RejoinRecord> record = session != 0 ? store.forSession(session) : store.forAddress(address, port);
    if (LobbyClient* client = lobby_.client(); client && record) client->setRejoinKey(record->credential);
    netSession_ = record ? record->credential.session : 0;
    return true;
}

void GameWindow::storeCredential(LobbyClient& client) {
    if (const std::optional<uint64_t> gone = client.takeForgotten()) { // refused for good, or another game
        RejoinStore().remove(*gone);
        if (netSession_ == *gone) netSession_ = 0;
    }
    const std::optional<RejoinCredential> credential = client.takeCredential();
    if (!credential) return;
    netSession_ = credential->session;
    if (RejoinStore().directory().empty()) { // no HOME / XDG_DATA_HOME: nowhere private
        std::cerr << "Netzwerkspiel: keine Rückkehr möglich (kein Datenverzeichnis)\n";
        return;
    }
    RejoinRecord record;
    record.credential = *credential;
    record.address = client.address();
    record.port = client.port();
    record.savedAt = int64_t(std::time(nullptr));
    std::string error;
    if (!RejoinStore().save(record, error)) std::cerr << "Netzwerkspiel: " << error << "\n"; // never the token
}

void GameWindow::forgetCredential() {
    if (netSession_ != 0) RejoinStore().remove(netSession_);
    netSession_ = 0;
}

// The host: the rejoined player's window asked for the state. It gets the messages this
// window still shows or has not taken (made while he was away, or while his window started).
void GameWindow::rejoinedPlayer(int slot, int peer) {
    if (!netHost_) return;
    std::vector<Notice> open;
    for (const Notice& n : screen_.messages().queued())
        if (n.text != kRecompNoticeText) open.push_back(n);
    for (const Notice& n : play_.game().queuedNotices()) open.push_back(n);
    netHost_->sendNotices(peer, noticesFor(open, slot, Authority::actingSlot(play_.game())));
    const RejoinViewMessage view{slot, rejoinWindows()};
    netHost_->shareRejoinView(view); // before the state that follows (every client)
    rejoinView(view);                // this window too
    if (options_.netTrace) std::cerr << "TRACE t=" << SDL_GetTicks() << " HOST rejoined slot=" << slot << " peer=" << peer << "\n";
}

// The host: the windows of the stop it shows now that open from the state at most once, and
// its slot window.
uint8_t GameWindow::rejoinWindows() {
    uint8_t w = 0;
    const EstatesView& estates = screen_.estates();
    if (estates.isOpen() && !estates.statistics() && !estates.forced()) w |= kRejoinTown;
    if (screen_.cardShop().isOpen()) w |= kRejoinShop;
    if (screen_.slotActive(screen_.presentationNow())) w |= kRejoinSlot;
    return w;
}

// A rejoined player's window runs. Itself: kept until the host's game is here (adoptRejoinView).
// Every other window: when he is the player whose input is taken, his windows shown here
// started from his old machine's input (their selections are in no state); they close and open
// again from the state as his new window opens them, so every machine shows the same. Nothing
// of his old input is awaited any more.
void GameWindow::rejoinView(const RejoinViewMessage& view) {
    if (netClient_ && view.slot == remoteSlot_) {
        rejoinView_ = view;
        return;
    }
    if (sharedOwner() != view.slot) return;
    ownerBusy_ = false; // an InputDone of his old machine never comes
    heldReplay_.reset();
    // What his input opened: the turn menu and its right-button menu (turnMenuDue opens ONFIELD
    // again), the card window, Statistik, Übersicht; the stop's town dialog and card shop.
    if (menu_.isOpen()) menu_.close();
    if (cards_.isOpen()) cards_.close();
    if (screen_.overview().isOpen()) screen_.overview().close();
    EstatesView& estates = screen_.estates();
    if (estates.isOpen() && !estates.forced()) estates.close();
    if (screen_.cardShop().isOpen()) screen_.cardShop().close();
    const Game& g = play_.game();
    const int p = g.currentPlayer();
    // The investment offer opens from its message, which the new window got again: its
    // selection back to Ja, 10,000 as there (the offer and its wait stay).
    if (screen_.invest().isOpen() && p >= 0) screen_.invest().restartChoice(g.cash(p));
    estatesStopSerial_ = view.windows & kRejoinTown ? -1 : g.turnSerial(); // open again only when shown
    estatesStopTown_ = p >= 0 ? g.townAt(g.playerField(p)) : -1;
    shopSerial_ = view.windows & kRejoinShop ? -1 : g.turnSerial();
}

// The rejoined window, at the host's first mirror: the stop's windows the host had already
// closed stay closed here, its slot window runs only when the host's does.
void GameWindow::adoptRejoinView() {
    if (!rejoinView_ || !netClient_ || !netClient_->mirrored()) return;
    const RejoinViewMessage view = *rejoinView_;
    rejoinView_.reset();
    const Game& g = play_.game();
    const int p = g.currentPlayer();
    if (!(view.windows & kRejoinSlot)) screen_.adoptSpin();
    estatesStopSerial_ = view.windows & kRejoinTown ? -1 : g.turnSerial();
    estatesStopTown_ = p >= 0 ? g.townAt(g.playerField(p)) : -1;
    shopSerial_ = view.windows & kRejoinShop ? -1 : g.turnSerial();
    if (options_.netTrace)
        std::cerr << "TRACE t=" << SDL_GetTicks() << " CLIENT rejoin view windows=" << int(view.windows) << "\n";
}

void GameWindow::updateRejoin() {
    if (!netHost_) return;
    if (LobbyHost* host = lobby_.host()) host->updateRunning(SDL_GetTicks(), int(netHost_->lostSlots().size()));
    // The pause question of a driver who is back closes; another lost one's opens next.
    LobbyScreen& pause = lobby_.screen();
    if (pause.mode() == LobbyScreen::Mode::Paused && pause.pauseAnswers() && !netHost_->lostSlots().count(pause.pausedSlot()))
        pause.close();
}

} // namespace dtvr
