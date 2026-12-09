// SPDX-License-Identifier: GPL-3.0-only
// Game controllers in the game window: the original joystick tick (seg2:8A30, keys
// into the SDL queue) and the RECOMP ADDITION of the other pad buttons, which need to
// know which window has the input (PadContext) and run the actions that are no key,
// with the on-screen keyboard for player names.
// Mapping and evidence: docs/formats.md "Joystick" / "Recomp pad layer".
#include "game_window.hpp"

namespace dtvr {

PadContext GameWindow::padContext() {
    const Game& g = play_.game();
    const bool recomp = recompMenu_.isOpen();
    const bool message = screen_.messages().open() || screen_.ownQuestion().open(); // A as Return there
    const bool risiko = g.phase() == Game::Phase::Risiko;
    // seg1:00D2: on a computer's turn the pad's recomp actions on rally.exe's windows (Y in
    // ONFIELD and the town dialog, the right stick in Umfeld) are dropped like the keys and
    // clicks they stand for; Start (the recomp menu) and the original keys' own filtering in
    // GameWindow::computerTurnFilter stay.
    const bool filtered = !recomp && computerInputFiltered();
    PadContext c;
    c.keyboard = !recomp && keyboard_.isOpen();
    // OPTION (returnActivates = false) and PLAYER (Return = Space on a button): A as Space.
    // A message over PLAYER (the quit question, the lobby's questions, recomp) takes A as Return.
    c.aIsSpace = !recomp && !c.keyboard && !message && (screen_.options().isOpen() || screen_.setup().isOpen());
    // A PLAYER name field (SBINPUT) has the focus: A opens the on-screen keyboard.
    c.nameField = c.aIsSpace && !screen_.options().isOpen() && screen_.setup().editingField() >= 0;
    // Recomp: a field of the join dialog: A opens the on-screen keyboard as on the names.
    const JoinView& join = screen_.joinDialog();
    if (join.isOpen() && !recomp && !c.keyboard && !message && join.form().fieldFocused()) c.nameField = true;
    // Backspace opens RIGHTBTN in the map's keys (seg4:01D1, handleKey) when no window
    // took it; in RIGHTBTN it chooses the checked "Zurück" (seg5:543D).
    const bool map = !modal_ && !screen_.estates().isOpen() && !risiko;
    const bool rightMenu = !recomp && !message && menu_.isOpen() && menu_.name() == "RIGHTBTN";
    c.backOpensMenu = map || rightMenu;
    c.surroundings = !recomp && !message && !filtered && screen_.surroundings();
    // ONFIELD's item 1031 has no MF_GRAYED / MF_DISABLED in the language file (flags 0).
    // Never while PLAYER (and its name fields or the on-screen keyboard) has the input.
    const bool setup = screen_.setup().isOpen() || keyboard_.isOpen();
    c.turnMenu = !recomp && !message && !setup && !filtered && menu_.isOpen() && menu_.name() == "ONFIELD";
    // PLAYER: F9 toggles the extra cards; OPTION: F9 opens the recomp menu (Grafik).
    c.yIsF9 = !recomp && !c.keyboard && (screen_.options().isOpen() || screen_.setup().isOpen());
    // The town dialog takes keys and clicks (seg1:4D79) when no window in front of it does
    // (modal_ covers messages, menus, the card window, the slot machine, scenes and the
    // other dialogs; the statistics variant is excluded by cardsShortcut); Y is its header
    // item Karte while no tab is open.
    c.townCards = !modal_ && !risiko && !filtered && !screen_.mouseControl().isOpen() && !screen_.stages().isOpen()
                  && !setup && screen_.estates().cardsShortcut();
    return c;
}

void GameWindow::updatePad() {
    if (keyboard_.isOpen() && !screen_.setup().isOpen() && !(lobbyKeyboard_ && lobby_.isOpen())
        && !(joinKeyboard_ && screen_.joinDialog().isOpen())) { // PLAYER went away
        keyboard_.close();
        lobbyKeyboard_ = false;
        joinKeyboard_ = false;
    }
    const PadContext c = padContext();
    RecompMenu& menu = recompMenu_.menu();
    // The Steuerung page waits for a button: none can arrive without a pad (keyboard
    // Escape, a click and the timeout end the wait too).
    const bool capturing = recompMenu_.isOpen() && menu.capturing();
    if (capturing && !options_.smokeTest && !controller_.connected())
        menu.cancelCapture("Kein Gamepad angeschlossen.");
    else if (capturing && !options_.smokeTest) menu.expireCapture(SDL_GetTicks());
    controller_.setMap(screen_.settings().pad); // the remapping, for every merged pad
    PadOutput a;
    if (PadRaw scripted; scripted_.takePad(scripted)) { // --press Pad:… (smoke tests)
        a = controller_.scripted(scripted, c, menu.capturing());
    } else if (!options_.smokeTest) {
        const bool focused = (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0; // seg2:8A35 GetFocus
        a = controller_.update(SDL_GetTicks(), screen_.settings().value[Settings::Joystick] != 0, focused, c,
                               recompMenu_.isOpen() && menu.capturing());
    } else {
        return;
    }
    if (a.captured >= 0 && recompMenu_.isOpen() && menu.capturing()
        && menu.capture(a.captured) == RecompMenu::Action::Changed) {
        applySettings(menu.settings()); // saved like every recomp menu change
        controller_.setMap(screen_.settings().pad);
    }
    if (a.pauseMenu) { // Start: the recomp menu as Escape opens it on the map (toggle like F8)
        const bool blocked = (quitAsked_ && screen_.messages().question()) || screen_.ownQuestion().open()
                             || screen_.film().active()
                             || screen_.intro().active() || screen_.sight().isOpen()
                             || screen_.mouseControl().isOpen();
        if (recompMenu_.isOpen()) recompMenu_.menu().close();
        else if (blocked) {}
        else if (screen_.options().isOpen()) // OPTION's own recomp link opens the page Grafik
            recompMenu_.menu().openAt(menuSettings(), !screen_.title(), "Grafik");
        else recompMenu_.menu().open(menuSettings(), !screen_.title());
        heldArrow_ = SDLK_UNKNOWN;
    }
    if (a.scroll != SDLK_UNKNOWN && c.surroundings) { // right stick: Umfeld's arrow step, no key event
        SDL_Event step{};
        step.type = SDL_KEYDOWN;
        step.key.state = SDL_PRESSED;
        step.key.keysym.sym = a.scroll;
        screen_.handleSurroundings(step);
    }
    if (a.handCards && c.turnMenu) { // Y: as choosing "Karte einsetzen" in ONFIELD
        sound_.play(2, 2); // seg5:5486: Plopp02 of a chosen item
        command(1031);
    }
    if (a.townCards && c.townCards // Y: as a click on the header item Karte (seg1:5FB3)
        && screen_.estates().chooseCards().kind == EstatesView::Action::Kind::Cards)
        openEstateCards();
    if (a.keyboard && c.nameField) openKeyboard();
    if (a.keyboardShift && c.keyboard) {
        keyboard_.toggleShift();
        if (const int fx = keyboard_.takeSound(); fx >= 0) sound_.play(2, fx);
    }
    if (a.keyboardAccept && c.keyboard) closeKeyboard(keyboard_.accept());
    // The on-screen keyboard's own pad reading (osk_pad.hpp): commands until one closes it.
    for (const OskCommand command : a.keyboardCommands) {
        if (!c.keyboard || !keyboard_.isOpen()) break;
        const ScreenKeyboardView::Result r = keyboard_.command(command);
        if (const int fx = keyboard_.takeSound(); fx >= 0) sound_.play(2, fx);
        if (r != ScreenKeyboardView::Result::None) { closeKeyboard(r); break; }
    }
}

void GameWindow::openKeyboard() {
    if (JoinView& join = screen_.joinDialog(); join.isOpen()) { // recomp: the join dialog's field
        const int row = join.form().focusedField();
        if (row < 0) return;
        joinKeyboard_ = true;
        keyboard_.open(row, join.form().field(row), join.form().fieldLimit(row));
        keyboard_.setHelp(keyboardHelp(screen_.settings().pad));
        sound_.play(2, 2);
        return;
    }
    const int slot = screen_.setup().editingField();
    if (slot < 0 || screen_.setup().fieldReadOnly(slot)) return; // recomp: a network player's name
    keyboard_.open(slot, screen_.setup().fieldText(slot), kNameFieldLimit); // the field's 19 (seg1:1D28)
    keyboard_.setHelp(keyboardHelp(screen_.settings().pad)); // the buttons in use
    sound_.play(2, 2); // Plopp02 like an activated SBBUTTON
}

// Modal over PLAYER: keys (also the pad's), text and the mouse go to the keyboard.
bool GameWindow::handleKeyboard(const SDL_Event& event) {
    if (!keyboard_.isOpen()) return false;
    if (!screen_.setup().isOpen() && !(lobbyKeyboard_ && lobby_.isOpen())
        && !(joinKeyboard_ && screen_.joinDialog().isOpen())) {
        keyboard_.close();
        lobbyKeyboard_ = false;
        joinKeyboard_ = false;
        return false;
    }
    // A pad event acts at once (recomp): the keyboard reads the pad now, not next frame.
    if (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP
        || event.type == SDL_CONTROLLERAXISMOTION) {
        if (!options_.smokeTest) updatePad();
        return true;
    }
    const bool input = event.type == SDL_KEYDOWN || event.type == SDL_KEYUP || event.type == SDL_TEXTINPUT
                       || event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP
                       || event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEWHEEL;
    if (!input) return false;
    const ScreenKeyboardView::Result r = keyboard_.handle(event);
    if (const int fx = keyboard_.takeSound(); fx >= 0) sound_.play(2, fx);
    if (r != ScreenKeyboardView::Result::None) closeKeyboard(r);
    return true;
}

void GameWindow::closeKeyboard(ScreenKeyboardView::Result result) {
    if (const int fx = keyboard_.takeSound(); fx >= 0) sound_.play(2, fx);
    if (result == ScreenKeyboardView::Result::Done) {
        if (joinKeyboard_) { // the join dialog's field (its own filter again)
            screen_.joinDialog().form().setField(keyboard_.slot(), keyboard_.text());
        } else if (lobbyKeyboard_) { // the lobby's name (SBINPUT's rules: the keyboard keeps them)
            lobby_.screen().setName(keyboard_.text());
            if (LobbyHost* host = lobby_.host()) host->setHostName(lobby_.screen().name());
        } else {
            screen_.setup().setName(keyboard_.slot(), keyboard_.text());
        }
    }
    lobbyKeyboard_ = false;
    joinKeyboard_ = false;
    keyboard_.close(); // the name field keeps the focus
}

} // namespace dtvr
