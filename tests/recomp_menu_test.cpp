// SPDX-License-Identifier: GPL-3.0-only
// The recomp menu (Escape): navigation, settings edits and commands.
#include "recomp_menu.hpp"

#include <cstdio>
#include <string>

using namespace dtvr;
using Action = RecompMenu::Action;
using Input = RecompMenu::Input;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static int pageIndex(const RecompMenu& m, const char* title) {
    for (size_t i = 0; i < m.pages().size(); ++i)
        if (m.pages()[i].title == title) return int(i);
    return -1;
}

int main() {
    RecompMenu m;
    CHECK(!m.isOpen() && m.input(Input::Accept) == Action::None);
    Settings base;
    m.open(base, true);
    // Opens on Weiterspielen; Accept resumes and closes.
    CHECK(m.isOpen() && m.page() == 0 && m.row() == 0 && m.inItems());
    CHECK(m.input(Input::Accept) == Action::Resume && !m.isOpen());

    // Commands of the pause page in a game: no save or load (the original MAIN1 / title
    // menus have them, user decision); without a game no original menu either.
    m.open(base, true);
    {
        const auto& pause = m.pages()[0].items;
        CHECK(pause.size() == 3 && pause[0].label == "Weiterspielen" && pause[1].label == "Originales Spielmen\u00fc"
              && pause[2].label == "Rallye beenden");
        for (const auto& item : pause)
            CHECK(item.label.find("speichern") == std::string::npos && item.label.find("laden") == std::string::npos);
    }
    CHECK(m.input(Input::Down) == Action::None && m.input(Input::Accept) == Action::OriginalMenu && m.isOpen());
    CHECK(m.input(Input::Down) == Action::None && m.input(Input::Accept) == Action::Quit);
    CHECK(m.input(Input::Down) == Action::None && m.row() == 0 && m.input(Input::Accept) == Action::Resume); // wraps
    m.open(base, true);
    CHECK(m.input(Input::Up) == Action::None && m.row() == 2 && m.input(Input::Accept) == Action::Quit); // wraps back
    m.open(base, false);
    CHECK(m.pages()[0].items.size() == 2 && m.input(Input::Down) == Action::None && m.input(Input::Accept) == Action::Quit);

    // Back from the pause page resumes; from another page it returns to the page list first.
    m.open(base, true);
    CHECK(m.input(Input::Back) == Action::Resume && !m.isOpen());
    m.open(base, true);
    const int graphics = pageIndex(m, "Grafik");
    CHECK(graphics > 0);
    m.focusPage(graphics);
    CHECK(!m.inItems() && m.input(Input::Right) == Action::None && m.inItems() && m.row() == 0);
    // Vollbild: Accept toggles, Left / Right step; the menu keeps its own copy.
    CHECK(m.input(Input::Accept) == Action::Changed && m.settings().fullscreen && !base.fullscreen);
    CHECK(m.input(Input::Right) == Action::Changed && !m.settings().fullscreen);
    CHECK(m.input(Input::Back) == Action::None && m.isOpen() && !m.inItems());
    CHECK(m.input(Input::Back) == Action::Resume && !m.isOpen());

    // Breitbild switches at once (the game window relayouts).
    m.open(base, true);
    m.focusPage(graphics);
    m.focusItem(2);
    CHECK(m.pages()[size_t(graphics)].items[2].field == RecompMenu::Field::Widescreen);
    CHECK(m.activate() == Action::Changed && m.settings().widescreen);
    CHECK(m.step(-1) == Action::Changed && !m.settings().widescreen);
    // Schriftglättung cycles 0..2 in both directions.
    m.focusItem(3);
    CHECK(m.settings().textSmoothing == 1 && m.step(1) == Action::Changed && m.settings().textSmoothing == 2);
    CHECK(m.step(1) == Action::Changed && m.settings().textSmoothing == 0 && m.valueText(m.pages()[size_t(graphics)].items[3]) == "Original");
    CHECK(m.step(-1) == Action::Changed && m.settings().textSmoothing == 2);
    // Audio: the master volume first (steps of 5, no wrap-around), then the original
    // MIDI switch; rally.exe only switches music, effects and voices on and off.
    const int audio = pageIndex(m, "Audio");
    m.focusPage(audio);
    const auto& items = m.pages()[size_t(audio)].items;
    CHECK(items[0].kind == RecompMenu::Kind::Slider && items[0].field == RecompMenu::Field::MasterVolume);
    m.focusItem(0);
    CHECK(m.settings().masterVolume == 100 && m.step(1) == Action::None && m.valueText(items[0]) == "100 %");
    CHECK(m.input(Input::Left) == Action::Changed && m.settings().masterVolume == 95);
    CHECK(m.setSlider(42) == Action::Changed && m.settings().masterVolume == 40 && m.setSlider(-3) == Action::Changed
          && m.settings().masterVolume == 0 && m.setSlider(1) == Action::None);
    // The levels of music, effects and voice (recomp, [Audio] MusicVolume / EffectsVolume /
    // VoiceVolume), each 0..100 in steps of 5, default 100.
    CHECK(items[1].field == RecompMenu::Field::MusicVolume && items[2].field == RecompMenu::Field::EffectsVolume
          && items[3].field == RecompMenu::Field::VoiceVolume && items[1].kind == RecompMenu::Kind::Slider);
    m.focusItem(1);
    CHECK(m.settings().musicVolume == 100 && m.input(Input::Left) == Action::Changed && m.settings().musicVolume == 95);
    m.focusItem(2);
    CHECK(m.setSlider(60) == Action::Changed && m.settings().effectsVolume == 60 && m.settings().musicVolume == 95);
    m.focusItem(3);
    CHECK(m.setSlider(0) == Action::Changed && m.settings().voiceVolume == 0 && m.valueText(items[3]) == "0 %");
    m.focusItem(4);
    CHECK(items[4].original && m.activate() == Action::Changed && m.settings().value[Settings::Midi] == 0);
    // Without sound sets the Klangset row is information only.
    m.focusItem(5);
    CHECK(m.row() == 4 && m.valueText(items[5]) == "nicht installiert");
    // With sets: the choice of the set.
    RecompMenu::Music music;
    music.ids = {"gm", "cd"};
    music.names = {"General MIDI", "CD-Audio"};
    music.pack = 0;
    music.playing = "a1";
    m.setMusic(music);
    const auto& rebuilt = m.pages()[size_t(audio)].items;
    CHECK(rebuilt[5].kind == RecompMenu::Kind::Choice);
    m.focusItem(5);
    CHECK(m.valueText(rebuilt[5]) == "General MIDI" && m.step(1) == Action::MusicChanged && m.music().pack == 1);
    CHECK(m.step(1) == Action::MusicChanged && m.music().pack == 0 && m.settings().masterVolume == 0);
    CHECK(m.valueText(rebuilt[6]) == "Stück a1");
    // Updating what plays keeps the focus; F8 opens the Audio page.
    music.playing = "b2";
    m.setMusic(music);
    CHECK(m.row() == 5 && m.valueText(m.pages()[size_t(audio)].items[6]) == "Stück b2");
    m.openAt(base, false, "Audio");
    CHECK(m.isOpen() && m.page() == audio && m.inItems() && m.row() == 0);
    const int game = pageIndex(m, "Spiel");
    m.focusPage(game);
    m.focusItem(1); // Computerzüge: 1x, 2x, 4x
    CHECK(m.settings().computerTempo == 1 && m.step(1) == Action::Changed && m.settings().computerTempo == 2);
    CHECK(m.step(1) == Action::Changed && m.settings().computerTempo == 4 && m.step(1) == Action::Changed
          && m.settings().computerTempo == 1 && m.step(-1) == Action::Changed && m.settings().computerTempo == 4);
    m.focusItem(2); // Animationstempo: only 1x and 2x
    CHECK(m.settings().animationTempo == 1 && m.step(1) == Action::Changed && m.settings().animationTempo == 2);
    CHECK(m.step(1) == Action::Changed && m.settings().animationTempo == 1);
    m.focusItem(3); // Wartezeit: four steps, separate from both tempos
    CHECK(m.step(-1) == Action::Changed && m.settings().pause == 3 && m.step(1) == Action::Changed && m.settings().pause == 0);
    CHECK(m.settings().computerTempo == 4 && m.settings().animationTempo == 1);

    // The controls page: a table (action, keyboard, pad) whose pad actions are Binding
    // rows; it scrolls (more rows than RecompMenu::kTableRows).
    const int controls = pageIndex(m, "Steuerung");
    m.focusPage(controls);
    CHECK(m.activate() == Action::None && m.inItems() && m.row() == 0);
    const RecompMenu::Page& table = m.pages()[size_t(controls)];
    CHECK(table.table() && table.columns.size() == 3 && !table.hint.empty());
    CHECK(m.valueText(table.items[0]) == "Pfeil hoch" && m.padText(table.items[0]) == "Kreuz hoch");
    const auto padRow = [&](const std::string& pad) {
        for (const RecompMenu::Item& i : table.items)
            if (m.padText(i) == pad) return &i;
        return static_cast<const RecompMenu::Item*>(nullptr);
    };
    // Every pad action has exactly one Binding row, and every row names both columns.
    int bindings = 0;
    bool complete = true;
    for (const RecompMenu::Item& i : table.items) {
        bindings += i.kind == RecompMenu::Kind::Binding;
        if (i.kind != RecompMenu::Kind::Command)
            complete = complete && !i.label.empty() && !i.value.empty() && !m.padText(i).empty();
    }
    CHECK(complete && bindings == kPadActionCount);
    for (const char* button : {"A", "B", "X", "Y", "Start", "Ansicht", "LB", "RB", "Links / rechts"})
        CHECK(padRow(button) != nullptr);
    CHECK(padRow("Links / rechts") && padRow("Links / rechts")->value == "Pfeiltasten, 2/4/6/8");
    CHECK(padRow("B") && padRow("B")->value == "Esc");
    CHECK(padRow("X") && padRow("X")->value == "Rücktaste");
    CHECK(padRow("LB") && padRow("LB")->value == "Umschalt+Tab" && padRow("RB")->value == "Tab");
    CHECK(padRow("Ansicht") && padRow("Ansicht")->value.find("Rücktaste") == 0);
    CHECK(padRow("A: Bildschirmtastatur") != nullptr);
    CHECK(padRow("LB/RB, RT, LT") != nullptr && padRow("LB/RB, RT, LT")->label == "Bildschirmtastatur: Cursor, Leerz., Fertig");
    const auto rowOf = [&](PadAction a) {
        for (size_t i = 0; i < table.items.size(); ++i)
            if (table.items[i].kind == RecompMenu::Kind::Binding && table.items[i].padAction == a) return int(i);
        return -1;
    };

    // Remapping: Accept waits for a button; the pad's button is bound.
    m.focusItem(rowOf(PadAction::Erase));
    CHECK(m.activate() == Action::None && m.capturing() && m.captureAction() == PadAction::Erase);
    CHECK(m.padText(table.items[size_t(rowOf(PadAction::Erase))]) == "Taste drücken …");
    // Meanwhile the keys do nothing but Escape / Backspace (Back), which cancel.
    CHECK(m.input(Input::Down) == Action::None && m.row() == rowOf(PadAction::Erase) && m.capturing());
    CHECK(m.input(Input::Back) == Action::None && !m.capturing() && m.isOpen() && m.settings().pad.isDefault());
    CHECK(!m.padNote().empty());
    // A free button (LT): bound, Changed.
    CHECK(m.activate() == Action::None && m.capture(int(PadPhysical::LT)) == Action::Changed && !m.capturing());
    CHECK(m.settings().pad.of(PadAction::Erase) == PadPhysical::LT && m.padText(m.pages()[size_t(controls)].items[size_t(rowOf(PadAction::Erase))]) == "LT");
    // A taken button: the two actions swap, and the note names the other one.
    m.focusItem(rowOf(PadAction::Confirm));
    m.activate();
    CHECK(m.capture(int(PadPhysical::B)) == Action::Changed);
    CHECK(m.settings().pad.of(PadAction::Confirm) == PadPhysical::B && m.settings().pad.of(PadAction::Cancel) == PadPhysical::A);
    CHECK(m.padNote().find("Getauscht") != std::string::npos && m.padNote().find("Abbrechen") != std::string::npos);
    CHECK(m.settings().pad.valid());
    // The info rows and the key line follow the map.
    CHECK(padRow("B: Bildschirmtastatur") != nullptr);
    CHECK(m.pages()[size_t(controls)].items[0].hint.find("Enter / B:") == 0); // the Confirm button in use
    CHECK(m.keyLine().find("Enter/B") != std::string::npos && m.keyLine().find("Esc/A") != std::string::npos);
    CHECK(keyboardHelp(m.settings().pad).find("B tippen") == 0);
    // The keyboard's shortcuts: LT is Erase now (bound), so only RT stays a shortcut.
    CHECK(keyboardHelp(PadMap{}).find("abbrechen\nLB/RB Cursor  RT Leerzeichen  LT zu Fertig") != std::string::npos);
    CHECK(keyboardHelp(m.settings().pad).find("RT Leerzeichen") != std::string::npos
          && keyboardHelp(m.settings().pad).find("LT zu Fertig") == std::string::npos);
    CHECK(padRow("LB/RB, RT") != nullptr && padRow("LB/RB, RT")->label == "Bildschirmtastatur: Cursor, Leerz.");
    // The same button again: unchanged.
    m.activate();
    CHECK(m.capture(int(PadPhysical::B)) == Action::None && m.settings().pad.of(PadAction::Confirm) == PadPhysical::B);
    // Invalid physical: ignored, still waiting; capture without waiting does nothing.
    m.activate();
    CHECK(m.capture(99) == Action::None && m.capturing());
    // Timeout: the clock starts on the first call.
    CHECK(!m.expireCapture(1000) && m.captureSecondsLeft(1000) == 8);
    CHECK(!m.expireCapture(1000 + RecompMenu::kCaptureMs - 1) && m.capturing());
    CHECK(m.expireCapture(1000 + RecompMenu::kCaptureMs) && !m.capturing());
    CHECK(m.capture(int(PadPhysical::X)) == Action::None);
    // Closing ends a wait.
    m.activate();
    m.close();
    CHECK(!m.capturing());
    m.open(m.settings(), true);
    m.focusPage(controls);
    m.activate();
    // The sticks choice and the reset.
    const RecompMenu::Page& table2 = m.pages()[size_t(controls)];
    int sticksRow = -1, resetRow = -1;
    for (size_t i = 0; i < table2.items.size(); ++i) {
        if (table2.items[i].field == RecompMenu::Field::PadSticks) sticksRow = int(i);
        if (table2.items[i].field == RecompMenu::Field::PadReset) resetRow = int(i);
    }
    CHECK(sticksRow >= 0 && resetRow > sticksRow && resetRow == int(table2.items.size()) - 1);
    CHECK(int(table2.items.size()) > RecompMenu::kTableRows); // the view scrolls
    m.focusItem(sticksRow);
    CHECK(m.step(1) == Action::Changed && m.settings().pad.swapSticks && m.padText(table2.items[size_t(sticksRow)]) == "Rechts / links");
    m.focusItem(resetRow);
    CHECK(m.activate() == Action::Changed && m.settings().pad.isDefault() && !m.padNote().empty());
    CHECK(m.activate() == Action::None); // already the defaults
    // Keyboard navigation reaches every selectable row (the reset too) and wraps.
    m.focusItem(0);
    int selectable = 0;
    for (const RecompMenu::Item& i : table2.items) selectable += i.kind != RecompMenu::Kind::Info;
    for (int i = 0; i + 1 < selectable; ++i) m.input(Input::Down);
    CHECK(m.row() == resetRow);
    CHECK(m.input(Input::Down) == Action::None && m.row() == 0);
    CHECK(controlsPage().title == "Steuerung");
    // Page list wraps.
    m.focusPage(0);
    CHECK(m.input(Input::Up) == Action::None && m.page() == int(m.pages().size()) - 1);
    m.focusPage(99); // ignored
    CHECK(m.page() == int(m.pages().size()) - 1);

    // LB / RB (Shift+Tab / Tab): the neighbour page, wrapping; in the entries they stay in
    // the entries (first selectable row), on the page list on the list.
    m.open(base, true);
    CHECK(m.inItems() && m.page() == 0);
    CHECK(m.input(Input::NextPage) == Action::None && m.page() == pageIndex(m, "Grafik") && m.inItems() && m.row() == 0);
    CHECK(m.input(Input::PrevPage) == Action::None && m.page() == 0 && m.inItems());
    // The last page is the Spielanleitung (recomp addition): entered, LB / RB / Tab then
    // switch its sections instead of the pages.
    const int manual = pageIndex(m, "Spielanleitung");
    CHECK(manual == int(m.pages().size()) - 1 && m.pages()[size_t(manual)].manual && controls == manual - 2);
    { // The network page (recomp, stage B3) between Steuerung and the Spielanleitung.
        const int network = pageIndex(m, "Netzwerkspiel");
        CHECK(network == manual - 1 && m.pages()[size_t(network)].items.size() == 2);
        CHECK(m.pages()[size_t(network)].items[0].command == Action::HostGame
              && m.pages()[size_t(network)].items[1].command == Action::JoinGame);
        CHECK(planCommand(Action::HostGame).hide && planCommand(Action::JoinGame).hide);
        RecompMenu english;
        english.setManualLanguage(ManualLanguage::English);
        english.open(base, true);
        CHECK(pageIndex(english, "Network game") >= 0 && pageIndex(english, "Netzwerkspiel") < 0);
    }
    CHECK(m.input(Input::PrevPage) == Action::None && m.page() == manual && m.inItems() && m.onManual());
    CHECK(m.manual().tab() == ManualState::Tab::Cards && m.manual().card() == 0);
    CHECK(m.input(Input::Right) == Action::None && m.manual().card() == 1);
    CHECK(m.input(Input::Down) == Action::None && m.manual().card() == 1 + ManualState::kColumns);
    CHECK(m.input(Input::NextPage) == Action::None && m.page() == manual && m.manual().tab() == ManualState::Tab::Fields);
    CHECK(m.input(Input::Down) == Action::None && m.manual().entry() == 1);
    CHECK(m.input(Input::PrevPage) == Action::None && m.manual().tab() == ManualState::Tab::Cards
          && m.manual().card() == 1 + ManualState::kColumns); // each section keeps its choice
    CHECK(m.input(Input::Accept) == Action::None && m.inItems());
    m.manual().selectCard(ManualState::kColumns); // column 0: Left leaves to the page list
    CHECK(m.input(Input::Left) == Action::None && !m.inItems() && m.page() == manual);
    CHECK(m.input(Input::Right) == Action::None && m.inItems()); // Right enters again
    CHECK(m.keyLine().find("Bereich") != std::string::npos);
    m.input(Input::Back); // to the page list
    CHECK(m.input(Input::NextPage) == Action::None && m.page() == 0 && !m.inItems());       // from the list: list
    CHECK(m.input(Input::NextPage) == Action::None && m.page() == 1 && !m.inItems());
    CHECK(m.settings().fullscreen == base.fullscreen); // switching pages changes nothing

    // Pause commands in the game window (planCommand): the quit question hides the menu
    // and its No brings it back; RIGHTBTN replaces it.
    {
        const CommandPlan quit = planCommand(Action::Quit);
        CHECK(quit.hide && quit.returnAfter);
        const CommandPlan original = planCommand(Action::OriginalMenu);
        CHECK(original.hide && !original.returnAfter);
        for (Action a : {Action::None, Action::Resume, Action::Changed, Action::MusicChanged}) {
            const CommandPlan p = planCommand(a);
            CHECK(!p.hide && !p.returnAfter);
        }
    }
    // resume: the menu opens again on the entry it hid from (Rallye beenden after a No),
    // with the current settings.
    {
        RecompMenu r;
        r.open(base, true);
        CHECK(r.input(Input::Up) == Action::None && r.input(Input::Accept) == Action::Quit);
        r.close();
        Settings changed = base;
        changed.fullscreen = !base.fullscreen;
        r.resume(changed);
        CHECK(r.isOpen() && r.page() == 0 && r.row() == 2 && r.inItems() && r.settings().fullscreen == changed.fullscreen);
        CHECK(r.input(Input::Accept) == Action::Quit);
        r.close();
        r.open(base, true);
        CHECK(r.row() == 0);
        // From a page list focus it returns there too.
        r.focusPage(pageIndex(r, "Audio"));
        r.close();
        r.resume(base);
        CHECK(r.isOpen() && r.page() == pageIndex(r, "Audio") && !r.inItems());
    }
    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("recomp_menu_test: OK");
    return failures != 0;
}
