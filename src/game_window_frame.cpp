// SPDX-License-Identifier: GPL-3.0-only
// What the game window does every frame (game_window.hpp): music, notices and their
// scenes, films, sounds after the drive, the automatic dialogs (town dialog, card
// shop, forced sale), autosave, the timed message window of computers, the finish,
// balance, announcement and victory sequences, the game's own update, the time
// limit and the turn menu.
#include "game_window.hpp"


#include "computer_replay.hpp"
#include "event_scenes.hpp"
#include "panel.hpp"

#include <algorithm>
#include <iostream>

namespace fs = std::filesystem;

namespace dtvr {

// seg7:0000 returns to seg5:018D once DS:9502 is gone (seg7:1CB6), whether p reached 555
// in state 11 (DestroyWindow seg7:1C9F) or Esc / Space / Enter / a click destroyed it
// (seg7:2118). The canvas then shows only bk.bmp (seg8:01B7): the map window "Map" is
// created later, invisible, by seg5:1C95 (seg5:01CD) and shown when a game starts
// (seg4:0E81). Recomp change (user decision 2026-11-25): rally.exe shows the logo again
// (seg5:0193 ... seg5:020C, docs/formats.md "Start and Blue Byte logo"); the rebuild
// goes straight to the title (seg8:03AB, seg5:0211). Called after the intro's own pass
// and after its input, so no frame of the game screen falls between intro and title.
void GameWindow::finishIntro() {
    if (!introShown_ || screen_.intro().active()) return;
    introShown_ = false;
    openTitle();
}

// Event places: the view zooms in on the place while its message is open, and the seg8
// handler's animation plays before its message (once per message). Also called after the
// frame's input (`unfocus` false): a message that came to the front there by a close (a key,
// a click, a network owner's replayed input) starts its scene before the frame is drawn, as
// rally.exe's handler runs it right after the earlier modal message returned (Steinschlag
// seg8:5A76: the scene seg8:6E0F at 5DD1, then the rock 0x826 seg6:273B at 5E72, then its
// message seg6:51EA at 5EBA). Without it the window drew one frame of the new message and,
// for the rockfall, wrote the rock before its scene (round mp-net-parity7, P6_F1e).
void GameWindow::followFrontMessage(bool unfocus) {
    const Notice* front = screen_.messages().front();
    if (front && front->focusX >= 0) {
        screen_.eventFocus(front->focusX, front->focusY);
        if (screen_.messages().frontSerial() != sceneSerial_) {
            sceneSerial_ = screen_.messages().frontSerial();
            if (const EventScene* scene = eventSceneForNotice(front->text)) {
                screen_.startEventScene(*scene, front->focusX, front->focusY, front->variant, screen_.sceneNow());
                sceneNotice_ = front->seq;
                // Protocol 29: a client counts the passes from the host window's start of it.
                const ShowState* show = netClient_ ? netClient_->show() : nullptr;
                if (show && front->seq >= 0 && show->sceneNotice == front->seq) screen_.alignEventScene(show->sceneStart);
            }
        }
    } else if (unfocus) {
        screen_.eventFocus(-1, -1);
    }
}

void GameWindow::updateFrame(int frame) {
    if (screen_.settings().value[Settings::Midi] != musicEnabled_) {
        musicEnabled_ = screen_.settings().value[Settings::Midi];
        music_.setEnabled(musicEnabled_ != 0);
    }
    if (music_.preferences().volume != screen_.settings().musicVolume) // [Audio] MusicVolume
        music_.setVolume(screen_.settings().musicVolume);
    if (!screen_.title()) music_.turn(play_.game().eventClock().turns);
    music_.tick();
    for (const auto& cue : play_.game().takeMusic()) if (!screen_.title()) music_.interrupt(cue);
    screen_.tickPresentation(SDL_GetTicks(), recompMenu_.isOpen());
    replayClock_.setPaused(replayClockStands(recompMenu_.isOpen(), screen_.messages().open(),
                                             townReplay_.active() || shopReplay_.active() || saleReplay_.active()),
                           SDL_GetTicks()); // the replay waits stand still
    replayClock_.update(SDL_GetTicks());
    updateLobby(); // the network lobby's connections (recomp, B3)
    // The host's time: steps that waited for a remote view and were answered or timed out are
    // made here (network policy; locally nothing waits). Their window follow-ups (the move
    // after FinishSpin, the drive after the last field) are the remote play round's (B4).
    for (const ClockEvent& made : play_.hostClock().advanceTo(SDL_GetTicks()))
        if (made.changed) report();
    updateNet(); // the network game's session (recomp, B4b)
    // seg2:6426 returns when the slot window has closed: then the move starts (66B9).
    if (play_.game().spinPending() && screen_.slotDone(play_.game().spinSerial(), screen_.presentationNow())
        && play_.hostClock().propose(ClockKind::FinishSpin).event.result)
        report();
    screen_.setNoticeLimit(noticeLimit(stopSequences())); // turnPlayer / shownPlayer
    screen_.holdDragoPlacement(stopSequences().announcementDue); // seg2:1486-154A: after seg7:372F
    screen_.advanceVehicles(screen_.presentationNow());
    shareViewPasses(); // a drive-on of this frame's drive goes with this frame (protocol 23)
    moving_ = screen_.vehicleMoving(play_.game().currentPlayer());
    // The pass of the drive that aligns on the last field (seg2:1CB0): a reversing direction
    // held right then is taken (seg2:3620) and the vehicle passes the field (Plopp01 and the
    // horn check, seg2:1F75 / 1F81); otherwise it stops there with Carb01 (seg2:207C).
    if (play_.game().lastFieldPending() && !moving_) {
        if (heldArrow_ == SDLK_UNKNOWN || !mainWindowCommand(heldArrow_)) play_.hostClock().propose(ClockKind::SettleLastField);
        else report();
        moving_ = screen_.vehicleMoving(play_.game().currentPlayer());
    }
    // seg3:3361: the Return Flugzeug posted is the first message after its handler, i.e.
    // after the balloon (seg3:3272) and the setting down in the town (seg3:3302).
    if (!screen_.carrying() && play_.game().flightReturnPending() && play_.hostClock().propose(ClockKind::FlightReturn).event.result) report();
    // The original handles a field when the vehicle has reached it (the arrival
    // runs after the drive), so its message waits for the drawn car like its sounds.
    // seg7:69B9: once the loop has noticed a flag at the end of its wait it repaints with
    // the button pressed and the light it met; a CHANCE then blinks for 2.4 s before its
    // result and the next level (seg7:6A79), a STOP shows text 41001 (seg7:69DE).
    if (play_.game().risikoPressSerial() != risikoPressSeen_) {
        risikoPressSeen_ = play_.game().risikoPressSerial();
        // Every press, a computer's too (seg7:6957 sends VK_RETURN, the only key seg7:6927
        // uses), goes through the window's input: the button and its light, kept for the
        // result text (drawResult); during a level the window draws Game::RisikoState's
        // last repaint.
        const int light = play_.game().risikoPressLight();
        screen_.risiko().press(play_.game().risikoPressButton(), light);
        if (play_.game().risikoPressButton() == 1) {
            screen_.risiko().blink(light, SDL_GetTicks());
            play_.holdRisiko(SDL_GetTicks() + RisikoView::kBlinkMs);
        }
    }
    // The original plays a field's sounds when the vehicle is on it: cues wait while the
    // drawn car still drives there.
    for (const SoundCue& c : play_.game().takeSounds())
        if (!screen_.title()) pendingSounds_.push_back(c);
    // A notice that follows the finish or the stage announcement waits for it (stop_order.hpp),
    // one after a pending pause (seg6:0F60) for it.
    int noticeEnd = noticeLimit(stopSequences());
    for (const SoundCue& c : pendingSounds_)
        if (c.pauseMs > 0) { noticeEnd = std::min(noticeEnd, c.afterNotice); break; }
    risikoInput_.hold(screen_.risiko().blinking(SDL_GetTicks())); // releaseRisikoInput after the notices
    if (!screen_.title() && !moving_ && !risikoInput_.held())
        for (Notice& n : play_.game().takeNoticesBefore(noticeEnd)) {
            noticesTaken_ = std::max(noticesTaken_, n.seq + 1);
            if (const auto cue = musicForNotice(n.text); !cue.empty()) music_.interrupt(cue);
            if (noticeEndsEvent(n.text)) eventMusicNotice_ = n.seq; // its message ends with seg1:275E
            // seg8:6FBF: the offer text (5321 + random(2) / 5401 + random(2)) belongs
            // to the investment window, not to the message window.
            const bool offerText = n.text == 5321 || n.text == 5322 || n.text == 5401 || n.text == 5402;
            if (offerText && play_.game().investmentOffer() != EventKind::None) {
                const auto t = screen_.texts().find(n.text);
                const std::string offer = t == screen_.texts().end() ? std::string() : formatNotice(t->second, n, play_.game());
                const Game& g = play_.game();
                screen_.invest().open(g.investmentOffer() == EventKind::Professor, offer, g.cash(g.currentPlayer()),
                                      SDL_GetTicks());
                continue;
            }
            screen_.messages().push(std::move(n));
        }
    followFrontMessage(true);
    screen_.setArrowHeld(heldArrow_ != SDLK_UNKNOWN); // DS:A77A for the view point stop
    // Card films (seg7:62AA): one after the other, modal, sound on channel 7.
    for (const FilmCue& f : play_.game().takeFilms())
        if (!screen_.title()) pendingFilms_.push_back(f);
    if (screen_.film().active()) {
        screen_.film().update(SDL_GetTicks());
        if (!screen_.film().active()) sound_.stop(7); // seg1:317D
    }
    if (!screen_.film().active() && !pendingFilms_.empty() && !moving_ && !screen_.messages().open()) {
        const FilmCue f = pendingFilms_.front();
        pendingFilms_.erase(pendingFilms_.begin());
        ++shows_.filmSerial; // recomp: counted for a network game's clients (protocol 20)
        if (screen_.film().start(f.film, f.loops, layout_.width, layout_.height, SDL_GetTicks(), netClient_ != nullptr)) { // centred
            const fs::path wav = findCaseInsensitive(screen_.root(), fs::path("butt") / "snd" / f.sound);
            if (!wav.empty()) sound_.playFile(7, wav); // seg1:2D40(7, …)
        }
    }
    screen_.setFilmsQueued(!pendingFilms_.empty()); // the slot window opens after them
    // The event handlers of seg8 (seg8:1E42, 2355, 2A01, 3BDA, 427F, 4933, 4EEA, 5A45,
    // 5EED, 6C41) call seg1:275E once their message has been closed: the event music
    // stops and the next background piece starts from the beginning.
    {
        const Notice* front = screen_.messages().front();
        const int shown = front ? front->seq : -1;
        if (noticeClosed(eventMusicNotice_, shown, noticesTaken_)) {
            eventMusicNotice_ = -1;
            music_.nextBackground();
        }
        // seg2:13E2: the reward's message of a stage with stages left ends the finish music.
        if (noticeClosed(stopMusic_.afterNotice, shown, noticesTaken_)) {
            stopMusic_.afterNotice = -1;
            music_.nextBackground();
        }
    }
    // rally.exe's message window is modal (seg6:51EA -> 0FB4): a sound after a message
    // in the code sounds only when it has been closed, one before it with its opening
    // (seg2:0EF1 moneywin, then 0F05). Every notice before the cue has to be settled.
    if (!moving_) {
        const Notice* front = screen_.messages().front();
        const int settled = front ? std::min(front->seq, noticesTaken_) : noticesTaken_;
        size_t played = 0;
        for (; played < pendingSounds_.size(); ++played) {
            const SoundCue& c = pendingSounds_[played];
            if (c.afterNotice > settled) break; // keeps the order of the cues
            if (c.pauseMs > 0) { // seg6:0F60: the passes run, nothing else moves on
                if (!pauseUntil_) // recomp: Computerzüge shortens it like the computer's messages
                    pauseUntil_ = SDL_GetTicks() + Uint32(screen_.settings().computerPauseMs(c.pauseMs));
                if (!SDL_TICKS_PASSED(SDL_GetTicks(), pauseUntil_)) break;
                pauseUntil_ = 0;
                continue;
            }
            sound_.play(c.channel, c.sound, c.loops);
        }
        pendingSounds_.erase(pendingSounds_.begin(), pendingSounds_.begin() + long(played));
    }
    // Message window and menu are modal (seg6:0FB4, SetCapture in seg5:578C).
    // A played card changes the turn state and closes the card window.
    if (cards_.isOpen() && turnState() != cardWindowState_) cards_.close();
    if (cardsFromEstates_ && !cards_.isOpen()) { // seg4:0AB0 / 0B27 -> seg1:8D1A
        cardsFromEstates_ = false;
        if (screen_.estates().afterCardWindow(play_.game().propertyMode())) sound_.play(2, 2); // the posted Enter
    }
    updateComputerCard(); // a computer's card press (seg3:4161): game_window_computer.cpp
    // seg3:1057: after text 403 the card window opens in discard mode (seg3:0887(0)) and
    // stays until a card is dropped (a computer's through updateComputerCard).
    if (!screen_.title() && !moving_ && play_.game().yellowCardPending() && !screen_.messages().open() && !cards_.isOpen()
        && !play_.game().isComputer(play_.game().currentPlayer()) && cards_.open(play_.game(), -1))
        cardWindowState_ = turnState();
    // The town dialog belongs to a stop in a town (seg2:1588 / 141A -> seg1:4BDD): once per
    // stop, at a destination after the finish and the reward's message. A computer's opens
    // once its plan is pending (Game::computerTown) and closes by the plan's replay.
    EstatesView& estates = screen_.estates();
    bool townDialogDue = false; // the stop's town dialog has not been opened yet
    {
        const Game& g = play_.game();
        const int p = g.currentPlayer();
        const int town = p >= 0 && g.phase() == Game::Phase::Arrived && (!g.isComputer(p) || g.computerTown().pending)
            ? g.townAt(g.playerField(p)) : -1;
        const bool shown = estatesStopSerial_ == g.turnSerial() && estatesStopTown_ == town;
        townDialogDue = town >= 0 && !shown && !estates.statistics() && options_.openEstates < 0;
        if (netClient_ && p >= 0 && g.isComputer(p)) {
            // A network client: a computer's town dialog and forced sale open and close by the
            // host window's steps (ComputerStepMessage, game_window_computer_net.cpp).
        } else if (estates.statistics()) {
            // Statistik stays until it is closed.
        } else if (options_.openEstates >= 0) {
            if (!estates.isOpen()) estates.open(options_.openEstates);
        } else if (town < 0) estates.close();
        else if (estates.isOpen() && estates.town() == town) {}
        else if (estates.isOpen() || townDialogMayOpen(shown, stopSequences(), modalState())) {
            estates.open(town, g.handCount(p) == 0);
            estatesStopSerial_ = g.turnSerial();
            estatesStopTown_ = town;
            townDialogDue = false;
            if (g.isComputer(p)) // protocol 14: the clients open it too
                shareComputerStep(ComputerWindow::Town, kComputerStepOpen, town, -1,
                                  g.handCount(p) == 0 ? kStepExtra : 0);
        }
    }
    updateComputerTown(); // a computer's town plan (seg1:49D4): game_window_computer_town.cpp
    SaveView& saveDialog = screen_.saveDialog();
    if (screen_.title()) { // nothing of the game runs behind the title
        if (!menu_.isOpen() && !saveDialog.isOpen() && !screen_.joinDialog().isOpen() && !screen_.setup().isOpen()
            && !screen_.stages().isOpen() && !screen_.options().isOpen()
            && !screen_.pictureShown() && !screen_.messages().open())
            openTitle();
    } else if (remoteSlot_ < 0 /* a network client saves nothing (B4b) */
               && autosaveDue({gameRunning_, play_.game().demo(), play_.game().humansLeft(),
                            play_.game().computerTurnRunning(),
                            play_.game().phase() == Game::Phase::Balance || play_.game().phase() == Game::Phase::Statement
                                || play_.game().investmentOffer() != EventKind::None, // seg2:07EF (offer inside) before 0837
                            play_.game().turnSerial(), autosaved_})) { // seg2:0837 -> seg8:A870
        std::string error;
        if (!screen_.saveSlots().saveAuto(play_.game(), error)) std::cerr << "Autosave: " << error << "\n";
        autosaved_ = play_.game().turnSerial();
    }
    // seg6:0FB4: while a computer is the current player (seg2:5C02) the modal message
    // window closes by itself after 2500 ms (DS:85AE) times the pause factor
    // (seg6:0E3A), 100 ms once a demo ends (DS:16), not while a film runs (DS:A050);
    // a human closes it.
    const Game& cur = play_.game();
    const Notice* shown = screen_.messages().front(); // DS:94E2 then: a sleeper's own (Notice::candidate)
    // A network player's message waits for his key on every machine (replayed, protocol 11).
    const int asked = shown && shown->candidate >= 0 ? shown->candidate : cur.currentPlayer();
    const bool computerWaits = asked >= 0 && cur.isComputer(asked);
    // Recomp, a network client: the host's window decides which message closes by itself
    // (ShowState::computerClosed, protocol 21); the client's mirror may have moved on to the
    // next player by the time its window shows the computer's last message.
    const bool hostClosed = netClient_ && shown
                            && std::find(hostComputerClosed_.begin(), hostComputerClosed_.end(), shown->seq)
                                   != hostComputerClosed_.end();
    if (!screen_.title() && (computerWaits || !cur.humansLeft() || hostClosed) && screen_.messages().open()
        && !screen_.film().active()) {
        const Uint32 wait = cur.demoEnding() ? 100 : Uint32(2500 * screen_.settings().pauseFactor())
                                             / Uint32(screen_.settings().computerTempo); // recomp: Computerzüge
        // The wait starts with the window: an event's animation plays before it (seg8).
        if (screen_.eventSceneActive(screen_.sceneNow())) messageShown_ = 0;
        else if (messageShown_ == 0) messageShown_ = SDL_GetTicks();
        // Recomp, a network client: the message closes when the host's has, not on this
        // window's clock.
        else if (netClient_ ? hostClosed : SDL_GetTicks() - messageShown_ > wait) {
            if (shown && netHost_) { // the host's closes for the clients (the last ones, increasing)
                if (!computerClosed_.empty() && computerClosed_.back() >= shown->seq) computerClosed_.clear();
                if (shown->seq >= 0) computerClosed_.push_back(shown->seq);
                if (computerClosed_.size() > ShowState::kMaxComputerClosed)
                    computerClosed_.erase(computerClosed_.begin());
            }
            screen_.messages().dismiss();
            messageShown_ = 0;
        }
    } else {
        messageShown_ = 0;
    }
    // seg1:4E39: the forced sale of a driver whose cash is negative after the stop; a
    // computer's opens once its list is pending (Game::computerSale, seg1:50D1).
    // Recomp, a network game: a forced sale this window closed stays in its game until the
    // owner's EndTurn has reached the host (and its state this window): not opened again,
    // unless the host refused that EndTurn (predicted_close.hpp).
    followPredictedClose(forcedClosed_, play_.game().forcedSale());
    if (play_.game().forcedSale() && !estates.isOpen() && !moving_ && !screen_.messages().open()
        && !forcedClosed_.holds(play_.game().turnSerial())
        && stopSequencesDone(stopSequences())
        && (!play_.game().isComputer(play_.game().currentPlayer()) || play_.game().computerSale().pending)) {
        estates.openForcedSale(play_.game().currentPlayer());
        if (play_.game().isComputer(play_.game().currentPlayer())) // protocol 14: the clients open it too
            shareComputerStep(ComputerWindow::Sale, kComputerStepOpen, play_.game().currentPlayer());
    }
    updateComputerSale(); // a computer's forced sale (seg1:50D1): game_window_computer_sale.cpp
    // The card shop of a stop on a card field (seg2:15AE -> seg3:4437); a computer's opens
    // once its plan is pending (Game::computerShop) and closes by the plan's replay.
    {
        const Game& g = play_.game();
        const bool shopDue = g.phase() == Game::Phase::Arrived && g.atCardField() && g.currentPlayer() >= 0
                             && (!g.isComputer(g.currentPlayer()) || g.computerShop().pending);
        const bool streamed = netClient_ && g.currentPlayer() >= 0 && g.isComputer(g.currentPlayer()); // by the host's steps
        if (!shopDue && !options_.cardShop && !streamed) screen_.cardShop().close();
        else if (shopDue && !moving_ && !screen_.carrying() && !screen_.cardShop().isOpen()
                 && shopSerial_ != g.turnSerial()) {
            shopSerial_ = g.turnSerial(); // once per stop
            screen_.cardShop().open(g);
            if (g.isComputer(g.currentPlayer())) shareComputerStep(ComputerWindow::Shop, kComputerStepOpen); // protocol 14
        }
    }
    updateComputerShop(); // a computer's card shop plan (seg3:4266): game_window_computer_shop.cpp
    screen_.intro().update(SDL_GetTicks());
    finishIntro();
    // The finish sequence (seg2:131D / 11DF -> seg7:2628) when the car has arrived.
    if (screen_.finish().update(SDL_GetTicks())) sound_.stop(0); // seg7:3555 -> WM_DESTROY -> seg1:3C3B
    // The year balance (seg2:07C5 -> seg8:88C6) at the year change.
    screen_.balance().update(SDL_GetTicks());
    // The next destination (seg2:1486 / 1453 -> seg7:372F(1 / 3)) after the finish.
    screen_.announcement().update(SDL_GetTicks());
    if (announceHeld_ && !screen_.announcement().active()) announceHeld_ = false;
    // seg2:153D / seg4:0EB5: after the announcement (and Dr. Drago's placement) seg1:275E.
    if (stopMusic_.afterAnnouncement
        && announcementMusicOver(screen_.announcement().active(), play_.game().fieldFollowUpPending())) {
        stopMusic_.afterAnnouncement = false;
        music_.nextBackground();
    }
    const std::optional<uint32_t> announceSeed = announceSeedReady();
    if (!screen_.title() && announceSeed
        && announcementMayStart(play_.game().announceSerial() != announceSeen_, stopSequences(), modalState(),
                                estates.isOpen(), play_.game().hasNoticesBefore(play_.game().announceNotice()))) {
        announceSeen_ = play_.game().announceSerial();
        announceHeld_ = true;
        music_.interrupt("a1"); // seg2:1449 / 147C: A1 (DS:1A52 / 1A55) before seg7:372F
        stopMusic_.afterAnnouncement = true;
        screen_.startAnnouncement(play_.game().announceMode(), play_.game().announceVariant(), SDL_GetTicks(), *announceSeed,
                                   netClient_ != nullptr);
        shows_.announceSeed = screen_.announcement().lightSeed(); // recomp: for the clients
        ++shows_.announceSerial; // recomp: counted for a network game's clients
    }
    if (!screen_.title() && play_.game().balanceSerial() != balanceSeen_ && !moving_ && !screen_.messages().open()
        && stopSequencesDone(stopSequences())) {
        balanceSeen_ = play_.game().balanceSerial();
        BalanceView::Commands commands; // the show's draws go through the game (round 144)
        commands.announce = [this](size_t i) {
            play_.hostClock().propose(ClockKind::BalanceAnnounce);
            const Game& g = play_.game();
            return i < g.balanceEntries().size() ? g.balanceEntries()[i].variant : -1;
        };
        commands.spoken = [this](size_t) { play_.hostClock().propose(ClockKind::BalanceSpeak); }; // seg8:913D
        commands.close = [this] {
            play_.hostClock().propose(ClockKind::BalanceClose);
            return play_.game().balanceClosing();
        };
        music_.interrupt("a1"); // seg2:0788: A1 (DS:1A23) before seg8:88C6, no volume change
        // without its bitmap no show (seg8:89C0); a network client's follows the host's (protocol 18)
        screen_.startBalance(SDL_GetTicks(), std::move(commands), netClient_ != nullptr);
        ++shows_.balanceSerial; // recomp: counted for a network game's clients
        balanceShown_ = true;
    }
    // seg1:58A7 / 58BB: the settled forced sale posts VK_BACK twice after seg6:0F60(0x2EE),
    // to the dialog itself (PostMessage to its hWnd, the window procedure's [bp+0xe]): a key
    // that reaches the destroyed dialog is lost (the second one, when the first closed it
    // because seg1:5816 had left the sale mode already), and seg1:00D2 drops both on a
    // computer's turn (round mp-net-parity5: they went to the main window, which opened
    // RIGHTBTN). Recomp, a network game (protocol 26): a human's are his window's input, posted
    // on his machine and replayed in the others' windows at that point of his stream
    // (sharePostedClose); a computer's are dropped everywhere as before.
    if (forcedCloseAt_ != 0 && SDL_GetTicks() >= forcedCloseAt_) {
        forcedCloseAt_ = 0;
        const int p = play_.game().currentPlayer();
        const bool human = p >= 0 && !play_.game().isComputer(p);
        if (!(netHost_ || netClient_) || !human) postForcedClose();
        else if (!elsewhere(p) && sharedOwner() == p && screen_.estates().isOpen() && screen_.estates().forced())
            sharePostedClose(); // the others' windows wait for it in his stream
    }
    // seg8:88C6 returns when the show ends: the player change goes on.
    if (balanceShown_ && !screen_.balance().active()) {
        balanceShown_ = false;
        music_.nextBackground(); // seg2:07D4 seg1:275E after seg8:88C6 / 8BC6 / 8B41
        if (play_.hostClock().propose(ClockKind::BalanceFinish).event.result) report();
    }
    // After the Master-Rallye: the victory (seg7:71C4), then the title (WM_COMMAND 0x424).
    screen_.victory().update(SDL_GetTicks());
    if (!screen_.title() && play_.game().phase() == Game::Phase::GameOver && stopSequencesDone(stopSequences())
        && !screen_.messages().open()) {
        if (!victoryShown_) { music_.interrupt("s"); victoryShown_ = screen_.startVictory(SDL_GetTicks(), netClient_ != nullptr) || true; }
        else if (!screen_.victory().active()) { victoryShown_ = false; openTitle(); }
    }
    screen_.updateSubtitles(SDL_GetTicks()); // the shows' SUBTITLE text of this frame
    if (!screen_.title()
        && finishMayStart(play_.game().finishSerial() != finishSeen_, modalState(),
                          play_.game().hasNoticesBefore(play_.game().finishNotice()))) {
        finishSeen_ = play_.game().finishSerial();
        music_.interrupt(play_.game().finishMusic());
        // seg2:13E2 follows the reward's message (seg2:13D0); not after the Master-Rallye.
        stopMusic_.afterNotice = play_.game().phase() == Game::Phase::GameOver ? -1 : play_.game().finishNotice();
        // a network client's follows the host's passes (protocol 19)
        screen_.startFinish(play_.game().finishField(), play_.game().finishPlayer(), SDL_GetTicks(), netClient_ != nullptr);
        ++shows_.finishSerial; // recomp: counted for a network game's clients
    }
    updateStatement(); // STAT (seg2:07E1 / 12A3): game_window_statement.cpp
    updateInvest();    // the investment offer (seg8:6FBF): game_window_dialogs.cpp
    // A finish or stage announcement still to be shown holds the game too (rally.exe runs
    // them inside the field action, seg2:11A6 ff.): no computer turn runs ahead of them.
    // seg4:0B76: every command closes ONFIELD first; a computer's first command comes from
    // state 2 / 3 (seg5:6DA3 / 6F4F) one pass after the card choice (state 1), through
    // seg6:1532, which waits seg6:0F60(1000) before it posts 0x406 / 0x407
    // (computer_replay.hpp). The choice itself is drawn when the menu closes (no other draw
    // of the game lies between).
    if (menu_.isOpen() && menu_.name() == "ONFIELD" && computerMenuTurn_ == play_.game().turnSerial()
        && frame > computerMenuFrame_ && play_.game().isComputer(play_.game().currentPlayer())
        && !netClient_ // a client closes it when the host's window has (ComputerStepMessage)
        && replayNow() - computerMenuAt_ >= computerFirstCommandMs(replayTiming())) {
        menu_.close();
        computerOpDone();
        shareComputerStep(ComputerWindow::Menu, 1); // protocol 14
    }
    modal_ = recompMenu_.isOpen() || lobby_.isOpen() || menu_.isOpen() || screen_.title() || gameWindowOpen()
             || !stopSequencesDone(stopSequences());
    const bool paused = std::any_of(pendingSounds_.begin(), pendingSounds_.end(),
                                    [](const SoundCue& c) { return c.pauseMs > 0; });
    // seg2:0864 -> 068F opens a computer's ONFIELD at its turn start before its state machine
    // runs (below). Recomp, a network game's host: a turn that passed to a computer in this
    // frame's session part (a network player's AutoEndTurn answered, updateNet) lets the
    // computer step only after its ONFIELD has opened, as locally (there the turn passes
    // by AutoEndTurn below, after the step, and ONFIELD opens in the same frame).
    const bool computerMenuFirst = netHost_ && !options_.rollAtStart && computerTurnMenuDue()
                                   && computerMenuTurn_ != play_.game().turnSerial();
    if (!modal_ && !moving_ && !paused && !computerMenuFirst
        && computerStepMayRun(play_.game().computerControls(), modalState()) && play_.update(SDL_GetTicks(), true))
        report();
    // seg2:1618: after the field action (its message, town dialog, card dialog or card
    // shop run modally) the original checks the forced sale (seg1:4E39) and calls
    // nextPlayer (seg2:06FC) at once: a human does not press Enter again.
    {
        Game& g = play_.game();
        const int p = g.currentPlayer();
        // A follow-up of the stop (Game::endTurn false) runs first: its message, the
        // announcement and Dr. Drago's placement are shown before the next call.
        // Recomp (round mp-net-turn2): every window, also for a network player's stop; the
        // host's step waits for his window's answer (HostClock).
        // A forced sale ends only through its window: seg2:1618 -> seg1:4E39 runs a human's
        // statistics in the modal loop seg6:0FB4 (seg1:50B0-50B4) until seg1:5748 destroys it
        // (DS:3FB8 != 3); nextPlayer (seg2:161D) comes after. Recomp, a network game: a window
        // closed on its predicted EndTurn proposes no AutoEndTurn while its game still has the
        // forced sale, so a refused EndTurn reopens the window (predicted_close.hpp) instead
        // of the turn ending past it (round mp-net-parity10).
        if (!modal_ && !moving_ && !screen_.title() && p >= 0 && !g.isComputer(p) && !awaitingOwner()
            && g.phase() == Game::Phase::Arrived && !g.forcedSale()
            && !estates.isOpen() && !townDialogDue && !g.hasNotices() && stopSequencesDone(stopSequences())
            && !g.yellowCardPending() && options_.openEstates < 0 && !options_.cardShop && play_.hostClock().propose(ClockKind::AutoEndTurn).event.result)
            report();
    }
    // [Setup] TimeOut: the 1000 ms timer of seg2:3ABD runs while the window is active.
    play_.host().setTimeLimit(screen_.settings().value[Settings::TimeOut] != 0); // a session rule (A3a)
    if (play_.game().timeLimitRunning() && !screen_.title() && !recompMenu_.isOpen() // paused in the recomp menu
        && (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS || options_.smokeTest)) {
        if (int(SDL_GetTicks() - timeLimitTick_) >= 1000) {
            timeLimitTick_ += 1000;
            if (int(SDL_GetTicks() - timeLimitTick_) >= 1000) timeLimitTick_ = SDL_GetTicks();
            if (const int fx = play_.hostClock().propose(ClockKind::TimeLimitSecond).event.result; fx >= 0) sound_.play(6, fx);
        }
    } else {
        timeLimitTick_ = SDL_GetTicks();
    }
    // Events of nextPlayer (seg8:1624) run before the turn menu: wait for messages and
    // films the game produced in this frame but the window has not taken yet.
    if (!modal_ && !moving_ && turnMenuDue() && !options_.rollAtStart && !play_.game().hasNotices()
        && pendingFilms_.empty())
        openMenu("ONFIELD");
    // seg2:0864 -> 068F opens ONFIELD at every turn start, a computer's too (no seg2:5C02
    // test there); once per turn, as the computer's first command closes it.
    else if (!modal_ && !moving_ && computerTurnMenuDue() && computerMenuTurn_ != play_.game().turnSerial()
             && !options_.rollAtStart && !play_.game().hasNotices() && pendingFilms_.empty()) {
        openMenu("ONFIELD");
        computerMenuTurn_ = play_.game().turnSerial();
        computerMenuFrame_ = frame;
        computerMenuAt_ = replayNow();
    }
    // A held arrow drives on field by field once the car has reached its field.
    // Recomp: a network client steps again only once the host's state of its last step has
    // arrived (its mirror's vehicle has not moved before; else a step per frame was sent).
    if (!modal_ && !moving_ && heldArrow_ != SDLK_UNKNOWN && play_.game().phase() == Game::Phase::Move
        && !elsewhere(play_.game().currentPlayer()) && !(netClient_ && netClient_->awaitingHost())
        && mainWindowCommand(heldArrow_))
        report();
    // seg2:8A30 every 80 ms while [Setup] Joystick is on: keys for the focused window.
    updatePad(); // without a device in smoke tests: only scripted pad presses (--press Pad:…)
    scripted_.pump(frame);
    if (SDL_Event typed; scripted_.takeText(typed)) handleEvent(typed); // --press Text:…
    if (const int drive = scripted_.takeDrive()) scriptedDrive(drive == 1);
}

// --press Drive / DriveStop (smoke tests): lets go of the arrow the last Drive held and,
// for Drive, holds the first arrow the current vehicle can step along without turning
// back (straight on first; back only in a dead end), as a player would keep a key down.
void GameWindow::scriptedDrive(bool hold) {
    auto post = [](SDL_Keycode key, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        e.key.keysym.sym = key;
        e.key.keysym.scancode = SDL_GetScancodeFromKey(key);
        SDL_PushEvent(&e);
    };
    if (scriptedDriveKey_ != SDLK_UNKNOWN) post(scriptedDriveKey_, false);
    scriptedDriveKey_ = SDLK_UNKNOWN;
    const Game& g = play_.game();
    if (!hold || g.phase() != Game::Phase::Move || g.currentPlayer() < 0) return;
    // In front of a barrier (seg2:2246) the vehicle never arrives (seg2:0D38): only the
    // reversing key goes on, so the helper holds it there.
    const bool barrier = g.barrierStopCell().x >= 0;
    if (!barrier && (g.lastFieldPending() || g.stepsTaken() >= g.allowance())) return; // the last field: let it settle
    static const SDL_Keycode kKeys[5] = {SDLK_UNKNOWN, SDLK_UP, SDLK_RIGHT, SDLK_DOWN, SDLK_LEFT};
    const Direction facing = Direction(g.facing(g.currentPlayer()) & 7);
    // The field visited least often in this turn first (a dead end is not taken twice),
    // straight on before the others, back last.
    if (driveTurn_ != g.turnSerial()) driveTurn_ = g.turnSerial(), driveVisits_.clear();
    if (barrier) {
        const Direction back = opposite(facing);
        if (back != Direction::None && int(back) <= 4) {
            scriptedDriveKey_ = kKeys[int(back)];
            post(scriptedDriveKey_, true);
        }
        return;
    }
    const int at = g.playerField(g.currentPlayer());
    const std::array<Direction, 5> order{facing, Direction::Up, Direction::Right, Direction::Down, Direction::Left};
    Direction best = Direction::None;
    int bestScore = 1 << 30;
    for (const Direction d : order) {
        if (d == Direction::None || int(d) > 4 || g.stepRefusedQuietly(d)) continue;
        const int next = at >= 0 && at < int(play_.board().fields.size())
                             ? play_.board().fields[size_t(at)].next[size_t(int(d) - 1)] : -1;
        const int score = 2 * driveVisits_[next] + (d == opposite(facing) ? 1 : 0);
        if (score < bestScore) best = d, bestScore = score;
    }
    if (best == Direction::None) return;
    ++driveVisits_[at];
    scriptedDriveKey_ = kKeys[int(best)];
    post(scriptedDriveKey_, true);
}

StopSequences GameWindow::stopSequences() {
    const Game& g = play_.game();
    StopSequences s;
    s.finishDue = g.finishSerial() != finishSeen_ || screen_.finish().active();
    s.announcementDue = g.announceSerial() != announceSeen_ || (announceHeld_ && screen_.announcement().active());
    s.finishNotice = g.finishNotice();
    s.announceNotice = g.announceNotice();
    s.dragoHandOverDue = screen_.dragoHandOverDue();
    s.dragoHandOverNotice = g.dragoHandOverNotice();
    s.dragoFormChangeDue = screen_.dragoFormChangeDue();
    s.dragoFormChangeNotice = g.dragoFormChangeNotice();
    s.carryDue = screen_.carrying();
    s.carryNotice = g.carryEvent().notice;
    return s;
}

ModalState GameWindow::modalState() {
    ModalState m;
    m.moving = moving_;
    m.messageOpen = screen_.messages().open();
    m.noticesQueued = play_.game().hasNotices();
    m.filmDue = !pendingFilms_.empty() || screen_.film().active();
    m.carrying = screen_.carrying();
    return m;
}

// The windows of rally.exe other than its menus that keep the game waiting (modal_).
bool GameWindow::gameWindowOpen() {
    return screen_.statement().isOpen() || screen_.messages().open() || cards_.isOpen() || screen_.saveDialog().isOpen()
           || screen_.estates().statistics() || screen_.overview().isOpen()
           || screen_.surroundings() || screen_.options().isOpen() || screen_.finish().active()
           || screen_.victory().active() || screen_.balance().active()
           || screen_.announcement().active() || firstAnnounceDue_ // recomp: a client's start announcement waits for the host
           || screen_.cardShop().isOpen()
           || screen_.selectPlayer().isOpen() || screen_.flight().isOpen()
           || screen_.nails().isOpen() || screen_.invest().isOpen() || screen_.film().active()
           || screen_.sight().isOpen() || screen_.intro().active()
           || screen_.dragoTravelling() // seg2:B454 / B55E wait for Dr. Drago
           || screen_.carrying()        // seg3:28ED: the balloon's loops run before the rest
           || screen_.seasonWipeActive() // seg8:1682 / 169F inside the player change
           // the slot machine and event animations run synchronously in rally.exe
           || screen_.slotActive(screen_.presentationNow()) || screen_.eventSceneActive(screen_.sceneNow())
           || play_.game().spinPending() // seg2:6426 returns only when its window has closed
           || screen_.risiko().blinking(SDL_GetTicks());
}

// The timing of the computer's waits in the windows (computer_replay.hpp): the pause
// factor of seg6:0EDE and DS:16, and the recomp's "Computerzüge" dividing them as it divides
// the message waits (user decision 2026-12-01; 1 = rally.exe's timing).
ReplayTiming GameWindow::replayTiming() const {
    ReplayTiming t;
    t.pauseFactor = screen_.settings().pauseFactor();
    t.demoEnding = play_.game().demoEnding();
    t.tempo = screen_.settings().computerTempo;
    return t;
}

} // namespace dtvr
