// SPDX-License-Identifier: GPL-3.0-only
// The running network game in the game window (recomp, stage B4b; game_window.hpp): the
// host's session and pause question, the client's mirror window.
#include "game_window.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <sstream>

namespace dtvr {

bool GameWindow::elsewhere(int slot) const {
    // A computer, or in a network client's window another player's slot: its input is
    // not this window's (like a human's input on a computer's turn, seg1:00D2), its
    // dialogs are not opened here and its messages close by themselves.
    if (play_.game().isComputer(slot)) return true;
    if (slot == replaySlot_) return false; // its owner's input replayed here (protocol 11)
    if (remoteSlot_ >= 0) return slot != remoteSlot_; // a client: every slot but its own
    return netHost_ && slot >= 0 && slot < kPlayerSlots // the host: a network player's slot
           && play_.host().control(slot).controller == Controller::RemoteHuman;
}

void GameWindow::startHostSession(LobbyHost& host) {
    std::vector<std::pair<int, int>> seats;
    for (int s = 0; s < kPlayerSlots; ++s)
        if (host.slots()[size_t(s)].kind == LobbySlotKind::Remote) seats.emplace_back(host.slots()[size_t(s)].peer, s);
    play_.hostClock().setPolicy(AckPolicy::Network); // wait for a network player's view
    // User decision 2026-12-02: the players' screen sizes do not matter. Tschüss and
    // Flugzeug avoid the area of the map window of one session-constant canvas, 1024
    // (Game::setMapCanvas, seg2:46C8; the largest original window, the rebuild's default),
    // whatever each machine displays.
    play_.host().setMapCanvas(1024);
    play_.host().setNetworkGame(true); // no takeover, no Mitspieler, the start's rules (recomp)
    std::array<bool, kPlayerSlots> follow{};
    for (const auto& seat : seats) follow[size_t(seat.second)] = true;
    screen_.setFollowSlots(follow); // a network player's slot window follows his (recomp)
    netHost_ = std::make_unique<NetHostSession>(host.transport(), play_.host(), play_.hostClock(), play_.game(),
                                                play_.board(), towns_, std::move(seats));
    netHost_->setEnglish(lobbyEnglish());
    netHost_->setPublishInterval(0); // every frame's changes with that frame (protocol 12)
    screen_.setFrameClock(true);
    screen_.setTrace(options_.netTrace);
    computerOps_ = hostComputerOps_ = 0;
    computerClosed_.clear();
    hostComputerClosed_.clear();
    netHost_->setSlotHook([this](const SlotShow& slot) { screen_.followSlot(slot); });
    netHost_->setViewPassHook([this](const ViewPassMessage& v) { screen_.followViewPass({v.turn, v.x, v.y, v.since}); });
    netHost_->setInputOwner([this] { return sharedOwner(); });
    netHost_->setInputHooks([this](const InputMessage& m) { replayInput(m); },
                            [this](int, uint64_t revision) { ownerInputDone(revision); });
    netHost_->setRejoin(&host.rejoin(), host.hello()); // protocol 32 (game_window_rejoin.cpp)
    netHost_->setRejoinHook([this](int slot, int peer) { rejoinedPlayer(slot, peer); });
    ownerBusy_ = false;
    ownerAwait_ = 0;
}

void GameWindow::startClientSession(LobbyClient& client) {
    int slot = -1;
    for (int s = 0; s < kPlayerSlots; ++s)
        if (client.lobby().slots[size_t(s)].kind == LobbySlotKind::Remote && client.lobby().slots[size_t(s)].peer == client.peer())
            slot = s;
    if (slot < 0) return; // not seated: nothing to play (spectators come later)
    netClient_ = std::make_unique<NetClientSession>(client.transport(), client.peer(), slot, play_.board(), towns_);
    netClient_->setMirror(&play_.game());
    netClient_->setClock([] { return uint32_t(SDL_GetTicks()); });
    screen_.setFrameClock(true);
    screen_.setSubtitlesFollowing(true); // the host's SUBTITLE text (protocol 20)
    screen_.setTrace(options_.netTrace);
    computerOps_ = hostComputerOps_ = 0;
    computerClosed_.clear();
    hostComputerClosed_.clear();
    netClient_->setViewPassHook([this](const ViewPassMessage& v) { screen_.followViewPass({v.turn, v.x, v.y, v.since}); });
    netClient_->setInputHooks([this](const InputMessage& m) { return takeReplay(m); },
                              [this](int, uint64_t revision) { ownerInputDone(revision); });
    netClient_->setOwnInputHook([this](const InputMessage& m) { ownInput(m); });
    netClient_->setComputerStepHook([this](const ComputerStepMessage& m) { return takeComputerStep(m); });
    netClient_->setRejoinViewHook([this](const RejoinViewMessage& m) { rejoinView(m); }); // protocol 32
    rejoinView_.reset();
    heldComputerStep_.reset();
    if (lobby_.screen().mode() == LobbyScreen::Mode::Paused) lobby_.screen().close(); // its pause is over
    ownerBusy_ = false;
    ownerAwait_ = 0;
    remoteSlot_ = slot;
    mirrorAnimsRestarted_ = false;
    play_.input().setRemote([this](CommandKind kind, int a, int b) { if (netClient_) netClient_->submit(kind, a, b); }, slot);
    play_.hostClock().setPolicy(AckPolicy::Mirror);
    play_.hostClock().setMirrorHook([this](const ClockStep& step) {
        if (options_.netTrace) std::cerr << "TRACE t=" << SDL_GetTicks() << " CLIENT proposes " << int(step.kind) << "\n";
        if (netClient_) netClient_->proposed(step.kind);
    });
    std::array<bool, kPlayerSlots> follow{};
    follow.fill(true);
    follow[size_t(slot)] = false; // only the own slot machine waits for this window's keys
    screen_.setFollowSlots(follow); // the others' follow their players' windows (computers': by themselves)
    netClient_->requestSnapshot(); // the lobby read the stream until now
    shows_ = ShowState{}; // the presentations are counted from here, as at the host
    lobby_.screen().close();
    screen_.setup().close(); // PLAYER as the joiner's window (recomp)
    setupClient_ = false;
    menu_.close();
    if (client.lobby().rejoined) std::cerr << "Netzwerkspiel: Fahrer " << slot + 1 << " zurück\n"; // protocol 32
    startGame(!client.lobby().resumed); // a reopened (or rejoined) game goes on without the start's announcement
}

// RECOMP: the host window's skippable presentations for the clients (ShowState): how many
// of each this window started in the network game and whether the last one still runs.
ShowState GameWindow::hostShow() {
    ShowState s = shows_;
    s.announceActive = screen_.announcement().active();
    s.announceProgress = screen_.announcement().progress(); // protocol 16
    s.finishActive = screen_.finish().active();
    s.finishPasses = s.finishActive ? screen_.finish().passes() : 0; // protocol 19
    s.victoryActive = screen_.victory().active();
    if (s.victoryActive) s.victoryProgress = screen_.victory().progress();
    s.vehicleAnims = screen_.vehicleAnimations();
    s.balanceActive = screen_.balance().active();
    s.balanceProgress = screen_.balance().progress(); // protocol 18
    s.filmActive = screen_.film().active(); // protocol 20
    s.filmFrames = screen_.film().frames();
    s.subtitle = screen_.subtitleShown();
    s.slot = screen_.slotShow(); // the host's own spin, or a network player's as he reported it
    const GameScreen::MapView view = screen_.mapView(); // the one screen's view (protocol 11)
    s.viewX = view.x;
    s.viewY = view.y;
    s.viewZoom = view.zoom;
    s.clockMs = SDL_GetTicks();
    s.computerOps = computerOps_;
    s.computerClosed = computerClosed_;
    s.cycleHeld = screen_.cycleStands(); // protocol 21; the running cycle's phase is no reason to send
    s.cyclePhase = s.cycleHeld ? screen_.cyclePhase() : 0;
    s.dragoAnim = screen_.dragoAnimation(); // protocol 22: changes with a record only
    s.labelTurn = screen_.labelTurn();
    s.sceneNotice = sceneNotice_; // protocol 29: the last event scene's notice and start
    s.sceneStart = sceneNotice_ >= 0 ? screen_.eventSceneStart() : 0;
    for (int slot : netHost_->lostSlots()) s.lostSlots |= uint8_t(1u << (slot & 7)); // protocol 24
    const GameScreen::AmbientOrigin ambient = screen_.ambientOrigin(); // protocol 15
    s.ambientX = ambient.x;
    s.ambientY = ambient.y;
    s.ambientSince = ambient.sinceMs;
    s.views = screen_.settings().value[Settings::Views] != 0;
    s.animations = screen_.settings().value[Settings::Animations] != 0;
    return s;
}

// RECOMP (user decision 2026-12-01: skipping is the host's and applies to all): a client
// ends a presentation the host's window has passed (skipped or ended) and does not start
// one the host is done with, so the next phase never shows behind a stale presentation.
// Both windows count their starts from the network game's start in the same order.
void GameWindow::followHostShow(const ShowState& host) {
    const Game& g = play_.game();
    using S = ShowState;
    // One presentation kind: end the running one the host passed; for one about to start,
    // follow the host's count (ShowState::follow): start it (the start site adds 1) or skip it.
    const auto one = [](bool active, bool pending, int32_t hostCount, bool hostActive, int32_t& own,
                        const std::function<void()>& stop, const std::function<void()>& markSeen) {
        if (active) {
            if (S::passed(hostCount, hostActive, own)) stop();
            return;
        }
        if (!pending) return;
        const S::Follow f = S::follow(hostCount, hostActive, own);
        if (f.start) {
            own = f.count - 1; // the start site counts it
        } else {
            own = f.count;
            markSeen();
        }
    };
    one(screen_.announcement().active(), g.announceSerial() != announceSeen_, host.announceSerial, host.announceActive,
        shows_.announceSerial,
        [this] {
            screen_.announcement().skip(SDL_GetTicks()); // the voice stops at once
            screen_.announcement().stop();
        },
        [this, &g] { announceSeen_ = g.announceSerial(); }); // never started here
    one(screen_.finish().active(), g.finishSerial() != finishSeen_, host.finishSerial, host.finishActive,
        shows_.finishSerial,
        [this] {
            screen_.finish().stop();
            sound_.stop(0); // as the host's skip (ZIEL's WM_DESTROY, seg7:4E28 -> seg1:3C3B)
        },
        [this, &g] { finishSeen_ = g.finishSerial(); });
    one(screen_.balance().active(), g.balanceSerial() != balanceSeen_, host.balanceSerial, host.balanceActive,
        shows_.balanceSerial, [this] { screen_.balance().stop(); }, [this, &g] { balanceSeen_ = g.balanceSerial(); });
    // Protocol 20: the card films, one after the other as the host's window played them.
    one(screen_.film().active(), !pendingFilms_.empty(), host.filmSerial, host.filmActive, shows_.filmSerial,
        [this] {
            screen_.film().stop();
            sound_.stop(7); // seg1:317D after the film, as at the host
        },
        [this] { pendingFilms_.erase(pendingFilms_.begin()); }); // the host has played it: never here
}

// RECOMP: a client starts an announcement only when the host's window runs it (its count
// one ahead of this window's, followHostShow) and with the host's light seed, so every
// machine announces the same destination with the same light (seg7:3D75 draws the jumps
// from the one game's rand()). Locally and at the host the window's own seed (0).
std::optional<uint32_t> GameWindow::announceSeedReady() const {
    if (!netClient_) return 0u;
    const ShowState* host = netClient_->show();
    if (firstAnnounceDue_ || !host || !host->announceActive || host->announceSerial != shows_.announceSerial + 1)
        return std::nullopt;
    return host->announceSeed;
}

// Developer option --net-trace: one line whenever the network game's visible state changes
// (side, phase, acting slot, windows, the input filter, the client's last command).
void GameWindow::traceNet() {
    if (!options_.netTrace || (!netHost_ && !netClient_)) return;
    const Game& g = play_.game();
    std::ostringstream o;
    o << (netHost_ ? "HOST" : "CLIENT") << " phase=" << int(g.phase()) << " cur=" << g.currentPlayer()
      << " acting=" << Authority::actingSlot(g) << " field=" << (g.currentPlayer() >= 0 ? g.playerField(g.currentPlayer()) : -1) << " steps=" << g.stepsTaken() << "/" << g.allowance() << " lf=" << g.lastFieldPending() << " bar=" << (g.barrierStopCell().x >= 0) << " spin=" << g.spinPending() << "/" << g.spinSerial()
      << " slot=" << screen_.slotActive(screen_.presentationNow()) << " menu=" << (menu_.isOpen() ? menu_.name() : "-")
      << " msg=" << (screen_.messages().open() ? screen_.messages().frontText() : 0)
      << " own=" << screen_.ownQuestion().open() // this machine's own quit question (round mp-net-parity13)
      << " town=" << screen_.estates().isOpen() << " cards=" << cards_.isOpen() << " invest=" << screen_.invest().isOpen()
      << " ann=" << screen_.announcement().active() << " modal=" << modal_ << " moving=" << moving_
      << " filtered=" << computerInputFiltered() << " elsewhere(cur)=" << (g.currentPlayer() >= 0 && elsewhere(g.currentPlayer()))
      << " rev=" << play_.host().revision();
    o << " shop=" << screen_.cardShop().isOpen() << " cops=" << computerOps_; // the computer's window steps
    if (netClient_) {
        o << "/" << hostComputerOps_ << " mirror=" << netClient_->mirrorRevision() << " awaiting=" << netClient_->awaitingHost();
        o << " desync=" << netClient_->mirrorCheck().mismatches() << "/" << netClient_->mirrorCheck().resyncs(); // protocol 31
    }
    if (netHost_) {
        o << " resyncs=" << netHost_->resyncsSent(); // protocol 31: mirrors sent again
        o << " held=" << netHost_->heldInputs(); // held + 1000 per peer whose press waits for InputDone
        o << " pending=";
        for (const PendingStep& p : play_.hostClock().pending()) o << int(p.step.kind) << ":" << p.client << (p.done ? "d" : "") << ",";
    }
    const std::string line = o.str();
    if (line == lastTrace_) return;
    lastTrace_ = line;
    std::cerr << "TRACE t=" << SDL_GetTicks() << " " << line << "\n";
}

void GameWindow::traceRevision(const char* part) {
    if (!options_.netTrace) return;
    const uint64_t r = netClient_ ? netClient_->mirrorRevision() : play_.host().revision();
    if (r == tracedRevision_) return;
    tracedRevision_ = r;
    std::cerr << "TRACE rev=" << r << " " << part << " pres=" << screen_.presentationNow() << "\n";
}

// This window's player drove on from a view point: the others follow (protocol 11 / 23). Sent
// right after the drive that made it (updateFrame), so the host's own reaches the clients in
// the frame part of the host frame it was made in, before their drive of that frame.
void GameWindow::shareViewPasses() {
    for (const GameScreen::ViewPass& v : screen_.takeViewPasses()) {
        const ViewPassMessage m{v.turn, v.x, v.y, v.since};
        if (netHost_) netHost_->shareViewPass(m);
        else if (netClient_) netClient_->sendViewPass(m);
    }
}

void GameWindow::updateNet() {
    traceNet();
    updateOwnerWindows(); // protocol 28 (game_window_share.cpp)
    shareViewPasses();
    if (netHost_) {
        // Protocol 12: this frame's clocks first; every client's window shows this frame
        // kPresentationDelayMs later (NetClientSession::update).
        screen_.setFrameHostMs(frameTicks_);
        netHost_->beginFrame(frameTicks_, screen_.presentationNow(), screen_.sceneNow());
        traceRevision("frame");
        netHost_->setShow(hostShow());
        netHost_->update();
        for (const std::string& n : netHost_->takeNotes()) std::cout << n << "\n";
        updateRejoin(); // protocol 32: a lost driver back, the LAN answer of the running game
        if (netHost_->paused()) { // the owner's machine is gone: his windows with it (protocol 28)
            unsigned lost = 0;
            for (int slot : netHost_->lostSlots()) lost |= 1u << (slot & 7);
            if (ownerWindows_.lostWith(lost)) closeOwnerWindows();
        }
        if (netHost_->paused() && !lobby_.isOpen()) {
            const int slot = *netHost_->lostSlots().begin();
            lobby_.screen().openPause(slot, play_.game().playerName(slot));
        }
    }
    if (netClient_) {
        updateHeldReplay(); // a held input whose point this window has reached now
        updateHeldComputerStep(); // a computer's window step held until the drive is there
        netClient_->update();
        // Protocol 31: a mirror that differed from the host's digest and its resync, in the
        // log only (stderr), never in the window.
        for (const std::string& line : netClient_->takeCheckLog())
            std::cerr << "NET t=" << SDL_GetTicks() << " " << line << "\n";
        if (const MirrorCheck& c = netClient_->mirrorCheck(); options_.netTrace && (c.checked() + 99) / 100 != tracedChecks_) {
            tracedChecks_ = (c.checked() + 99) / 100; // --net-trace: the first comparison, then every hundred
            std::cerr << "TRACE t=" << SDL_GetTicks() << " digests checked=" << c.checked() << " skipped=" << c.skipped()
                      << " differed=" << c.mismatches() << " resyncs=" << c.resyncs() << "\n";
        }
        screen_.followFieldMarks(netClient_->takeFieldMarks()); // the states' drive times (round mp-net-parity9)
        if (!mirrorAnimsRestarted_ && netClient_->mirrored()) { // the host's game is here
            mirrorAnimsRestarted_ = true;
            screen_.restartVehicleAnimations();
        }
        adoptRejoinView(); // protocol 32: a rejoined window's first mirror
        if (const TickMessage* f = netClient_->frame()) // the host frame shown: its clocks
            screen_.followFrame(f->hostMs, f->presentationMs, f->sceneMs, SDL_GetTicks());
        traceRevision(netClient_->frameTaken() ? "frame" : "frame-none");
        followHost();
        const Game& g = play_.game(); // this player's own spin: its events for the others
        if (g.currentPlayer() == remoteSlot_ && screen_.slotPlayedHere()) netClient_->sendSlotShow(screen_.slotShow());
        if (netClient_->lost()) {
            std::cerr << "Netzwerkspiel: " << netClient_->reason() << "\n";
            // Protocol 32: the host ended the game (SessionEnd on this session's connection) or
            // the game is over: the stored credential would never take the driver back. A
            // closed or silent connection alone keeps it (the host may wait for him).
            if (netClient_->sessionEnded() || play_.game().phase() == Game::Phase::GameOver) forgetCredential();
            // The host's end of the victory ends its session (openTitle): the show is over.
            if (screen_.victory().active() && screen_.victory().following()) {
                screen_.victory().stop();
                victoryShown_ = false;
            }
            openTitle(); // ends the network game (endNetworkGame)
        }
    }
}

// A client's window takes the host window's show (ShowState) of the host frame it shows:
// after the frame's first part (update) and after its input part (eventsPart). A computer's
// window steps come in the stream as the host made them (ComputerStepMessage).
void GameWindow::followHost(bool eventsPart) {
    if (!netClient_) return;
    if (eventsPart) netClient_->drainEvents();
    if (const ShowState* show = netClient_->show()) {
        followHostShow(*show);
        if (firstAnnounceDue_ && netClient_->mirrored()) { // the host's game is here: its start
            firstAnnounceDue_ = false;
            beginStartAnnouncement(show->announceSerial == 1 && show->announceActive, show->announceSeed);
        }
        // Protocol 16: the running announcement (the host's count) follows the host's loop.
        if (screen_.announcement().active() && show->announceActive && show->announceSerial == shows_.announceSerial)
            screen_.announcement().followHost(show->announceProgress);
        // Protocol 18: the running year balance follows the host's show likewise.
        if (screen_.balance().active() && show->balanceActive && show->balanceSerial == shows_.balanceSerial)
            screen_.balance().followHost(show->balanceProgress);
        // Protocol 19: the running finish and victory likewise.
        if (screen_.finish().active() && show->finishActive && show->finishSerial == shows_.finishSerial)
            screen_.finish().followHost(show->finishPasses);
        screen_.victory().followHost(show->victoryProgress, show->victoryActive);
        // Protocol 20: the running card film shows the host's frames, the shows' SUBTITLE its text.
        if (screen_.film().following() && show->filmActive && show->filmSerial == shows_.filmSerial)
            screen_.film().followHost(show->filmFrames);
        screen_.followSubtitle(show->subtitle);
        screen_.holdCycle(show->cycleHeld, show->cyclePhase); // the host's standing cycle (protocol 21)
        screen_.followSlot(show->slot); // another player's spin as his window plays it
        if (!screen_.title()) screen_.followView(GameScreen::MapView{show->viewX, show->viewY, show->viewZoom});
        hostComputerOps_ = show->computerOps;
        hostComputerClosed_ = show->computerClosed;
        // Round mp-net-parity8 (P7_F1c / P7_F1f): the host's window closed a computer's
        // message in its frame logic, and the list comes with the frame's input part, after
        // this window's frame logic: closed here at once, in the same host frame (it closed a
        // frame later). The next message's scene starts after the input (followFrontMessage).
        if (const Notice* shown = screen_.messages().front();
            shown && screen_.messages().open() && !screen_.title()
            && std::find(hostComputerClosed_.begin(), hostComputerClosed_.end(), shown->seq) != hostComputerClosed_.end()) {
            screen_.messages().dismiss();
            messageShown_ = 0;
        }
        screen_.followAmbientOrigin({show->ambientX, show->ambientY, show->ambientSince});
        screen_.followVehicleAnimations(show->vehicleAnims); // protocol 19
        screen_.followDragoAnimation(show->dragoAnim);       // protocol 22
        screen_.followLabelTurn(show->labelTurn);
        if (show->sceneNotice >= 0 && show->sceneNotice == sceneNotice_) // protocol 29: the host's start
            screen_.alignEventScene(show->sceneStart);
        followHostSettings(*show);
        followHostPause(show->lostSlots);
    }
}

// The network game ends (recomp): the client's connection is gone, or host or client left
// for the title (MAIN1's Neues Spiel, 1060). Nothing of the session survives, so a game
// loaded or started afterwards is a local game and never reaches the other machines.
// RECOMP (round mp-net-hotseat): a client's window shows the view points and the map's
// animations as the host's does ([Setup] Views, Animations); its own come back afterwards.
void GameWindow::followHostSettings(const ShowState& host) {
    Settings s = screen_.settings();
    if ((s.value[Settings::Views] != 0) == host.views && (s.value[Settings::Animations] != 0) == host.animations) return;
    if (!localSettings_) localSettings_ = s;
    s.value[Settings::Views] = host.views ? 1 : 0;
    s.value[Settings::Animations] = host.animations ? 1 : 0;
    screen_.applySettings(s);
}

void GameWindow::endNetworkGame() {
    if (!netHost_ && !netClient_) return;
    if (netHost_) netHost_->endSession(); // protocol 32: for good (the title, the game's end)
    netHost_.reset();
    netClient_.reset();
    play_.input().setRemote({}, -1);
    play_.hostClock().setPolicy(AckPolicy::Local);
    play_.hostClock().setMirrorHook({});
    play_.host().setNetworkGame(false);
    play_.host().setMapCanvas(layout_.baseWidth); // this machine's original canvas again
    remoteSlot_ = -1;
    replaySlot_ = -1;
    heldReplay_.reset();
    heldComputerStep_.reset();
    computerOps_ = hostComputerOps_ = 0;
    computerClosed_.clear();
    hostComputerClosed_.clear();
    ownerBusy_ = false;
    ownerAwait_ = 0;
    closeOwnerWindows(); // the owner's windows shown here end with the network game (protocol 28)
    quitShared_ = false;
    screen_.setFollowSlots({});
    screen_.setCycleClock(0);
    screen_.setFrameClock(false);
    screen_.setSubtitlesFollowing(false);
    screen_.holdCycle(false);
    if (localSettings_) screen_.applySettings(*localSettings_); // this machine's own again
    localSettings_.reset();
    showSeen_ = 0;
    firstAnnounceDue_ = false;
    lobby_.close();
}

void GameWindow::answerPause(const LobbyScreen::Result& r) {
    if (!netHost_) return;
    const bool done = r.kind == LobbyScreen::Result::Kind::GiveComputer ? netHost_->giveToComputer(r.slot)
                                                                       : netHost_->giveToHost(r.slot);
    if (options_.netTrace) std::cerr << "TRACE pause answer=" << int(r.kind) << " slot=" << r.slot << " done=" << done << "\n";
    if (done) {
        std::array<std::string, kPlayerSlots> seats = play_.game().networkSeats(); // no longer a network
        seats[size_t(r.slot & 7)].clear();                                          // player's slot
        play_.game().setNetworkSeats(seats);
        if (r.kind == LobbyScreen::Result::Kind::GiveHost) { // the host's keys drive that slot now
            std::array<bool, kPlayerSlots> follow{};
            for (int s = 0; s < kPlayerSlots; ++s)
                follow[size_t(s)] = play_.host().control(s).controller == Controller::RemoteHuman;
            screen_.setFollowSlots(follow);
        }
        lobby_.screen().close();
        return;
    }
    lobby_.screen().note(lobbyEnglish() ? "Not now: a computer takes over at the start of a turn."
                                        : "Jetzt nicht: ein Computer übernimmt am Anfang eines Zuges.");
}

// RECOMP (protocol 24, round mp-net-parity8): while a network player's connection is gone the
// host's window asks whether a computer or the host drives on (answerPause), and the game waits
// for that answer; a client showed nothing and stood still. It now shows the same window
// without the choices, except while its own player's input is taken (his turn goes on).
void GameWindow::followHostPause(uint8_t lostSlots) {
    LobbyScreen& pause = lobby_.screen();
    const bool shown = pause.mode() == LobbyScreen::Mode::Paused && !pause.pauseAnswers();
    const bool waits = lostSlots != 0 && sharedOwner() != remoteSlot_ && !screen_.title();
    if (ownerWindows_.lostWith(lostSlots)) closeOwnerWindows(); // a lost owner's windows (protocol 28)
    // Protocol 32: a driver back while another is still missing: the window names that one.
    const bool stale = shown && waits && !(lostSlots & (1u << (pause.pausedSlot() & 7)));
    if (waits && (!lobby_.isOpen() || stale)) {
        int slot = 0;
        while (!(lostSlots & (1u << slot))) ++slot;
        pause.openPause(slot, play_.game().playerName(slot), false);
    } else if (!waits && shown) {
        pause.close();
    }
}

} // namespace dtvr
