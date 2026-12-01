# Native start and Escape menus

Status: the in-game menu is implemented (`src/recomp_menu.{hpp,cpp}` model,
no SDL; `src/recomp_menu_view.{hpp,cpp}` drawing and input; tests in
`tests/recomp_menu_test.cpp`). Escape opens it on the map, where rally.exe's Escape
opens RIGHTBTN like Backspace (seg4:01D1; deliberate deviation), and in a menu without
a checked item such as ONFIELD, where rally.exe's Escape does nothing. Backspace and
the entry "Originales Spielmenü" keep RIGHTBTN. On a computer's turn Escape (and a right
click) never reach the menu: seg1:00D2 hands them to seg1:01D7, which takes the computer
over as a human, or in the demo without humans ends it (seg1:021D, back to the title);
during a Steuerlos drive (from the start of the move, seg2:0A2F, to the Return of the
arrival, seg2:0CF9, while DS:10 holds the driver's status) they do nothing; before the
spin a computer under Steuerlos is taken over like any other (docs/formats.md "Taking
over a computer"). Windows that clear DS:94C4 (OUTLINE, OPTION, ZIEL, SIEG, BILANZ) take
Escape themselves; no takeover there.
An open recomp menu still takes Escape first (it closes).
Deliberate deviation: in the title menu MAIN, rally.exe's Escape posts the checked item (seg5:543D:
GETMENUSTATE & MF_CHECKED → WM_COMMAND), which is "Neues Spiel"; the recomp opens its
menu there instead. MAIN1 (Weiter spielen) and RIGHTBTN (Zurück) keep seg5:543D. Pages: Pause, Grafik,
Audio, Spiel, Steuerung, Netzwerkspiel (stage B3: Spiel eröffnen / Spiel beitreten open the network
lobby, docs/architecture.md "Stand B3"; German or English after the edition), Spielanleitung. While it is open the game loop treats it as modal and the
time limit stops. The Audio page holds the master volume, the levels of music,
effects and speech, and the sound set (F8 opens it; the former F8 overlay is gone);
the options window opens the menu through its recomp entry "Weitere Einstellungen".
**Levels (user decision 2026-11-30, round audio-levels):** after Gesamtlautstärke
come the sliders Musiklautstärke, Effektlautstärke and Sprachlautstärke (0–100 %,
steps of 5, `[Audio] MusicVolume` / `EffectsVolume` / `VoiceVolume`, default 100
each). rally.exe has only on / off switches and runs its devices at full volume
(seg5:2164 / 2194, round 132); the relation of MIDI music and samples was set by the
player's sound-card mixer, which the program never touches. The recomp's sound sets
carry measured playback gains instead (docs/soundtracks.md "Levels"), so at 100 %
each the background music sits about 8 LU below the effects; the sliders let the
player move from there. Music no longer starts at a fixed 100 %: it follows
Musiklautstärke. The levels scale each source before the mix (src/audio_mix.cpp
`scaleLevel`, src/sound.cpp, the music in `MusicStream`), the master volume the
sum. The controller's Start (Menu) button opens and closes it on the Pause page
(src/game_window_pad.cpp); Tab / Shift+Tab (the pad's RB / LB) go to the next /
previous page, staying in the entries when the page has any. The page Steuerung
(`controlsPage(PadMap)`, pad rounds 3 and 4) is a table page with the columns
Aktion / Tastatur / Gamepad, drawn compactly in one font size that fits every cell,
with its own footer hint (the [Setup] Joystick gate, merged pads). It shows twelve
rows at once and scrolls with the focus (▲ / ▼ in the heading row; the mouse wheel
moves the focus). Rows: one **Binding** row per pad action (four directions,
Bestätigen, Abbrechen, Recomp-Menü, Originales Spielmenü, Schließen/Löschen,
Karte/F9, Seite zurück / vor), the stick choice "Fahren / Umfeld (Sticks)" (Links /
rechts or Rechts / links), four info rows (names, the on-screen keyboard's
shortcuts, stage count, display keys) and
the command **Standard wiederherstellen**. Enter / A on a Binding row waits for a
pad button ("Taste drücken …", the footer counts down 8 s); the pressed button is
bound, and when another action had it the two swap and the footer says so
("Bestätigen jetzt auf B. Getauscht: Abbrechen jetzt auf A."). Escape / Backspace
or any click cancel the wait; without a pad it ends at once. Every action always
keeps a button of its own, so the menu stays reachable with the pad; keyboard and
mouse always work on the page. Changes are saved at once in `[Gamepad]` of the
recomp settings (docs/formats.md "Recomp pad layer", round 4). The texts are recomp
texts and must follow `src/pad_input.cpp`, `src/pad_map.cpp` and the game window's
keys; `tests/recomp_menu_test.cpp` checks every action's row, capture, swap,
timeout and reset. The footer's key line and the on-screen keyboard's help line name
the buttons in use (Tab/RB, Enter/A, Esc/B by default).
Pause commands (`planCommand`, `src/game_window_input.cpp`): Weiterspielen,
"Originales Spielmenü" (replaces the menu with RIGHTBTN) and "Rallye beenden" (the
recomp menu hides for the original quit question; a No brings it back on the same
entry). The Pause page has no save or load entries (user decision, 2026-11-26):
saving and loading stay with the original menus as in rally.exe, MAIN1's "Spiel
speichern" (1062, seg4:07B8 → seg8:B157(1)) and the title menu's "Spiel laden"
(1021). The pad's A is exactly the keyboard's Enter here (one Return per press,
src/pad_input.cpp).
Not yet: help pages and multiplayer entries. Keyboard keys are not remappable
(user decision). The sections below are the earlier design draft; where they differ
from the implemented menu above, the implemented menu and the original windows win.

## Spielanleitung (recomp addition)

User decision (2026-11-30, mockup B): the last page explains the cards, the fields and
Dr. Drago. rally.exe has no such page; its F1 help is not rebuilt as in-game help.
The page has three sections, Karten / Felder / Dr. Drago (English edition: Manual,
Cards / Spaces / Dr. Drago). Karten shows a grid of all 41 cards (8 per row) with
the card pictures of the installation, loaded at run time like the card window
(`bmp/<n>/<language>/<n>card_NN.bmp`, seg3:0488), and the chosen card large with
name, kind, number and description. Felder and Dr. Drago are lists; the field kinds
carry the info panel's field marks (`BLAU`, `ROT`, `GELB`, `LILA` of
`sbs/<n>_assort.sbs`). The texts are our own wording of the rules rebuilt in
docs/formats.md (src/manual_text.cpp), German for the German edition and English
for the US English one (the `dat/lan.inf` letter); no text of the game or of its
printed manual is copied. German card names are the card table's
(src/cards.cpp); English names follow the labels on the English card pictures.

Input: Enter / Right (or a click) enters the page; the arrows move in the card grid
(Left in the first column returns to the page list) or the list; Tab / Shift+Tab and
the pad's RB / LB switch the sections while inside (on the page list they still
switch pages); the mouse wheel moves the choice; Escape / Backspace / B go back to
the page list. Each section keeps its choice. State and navigation:
src/manual.{hpp,cpp} (no SDL), drawing and mouse: src/manual_view.cpp.

## Before a game

The game starts with rally.exe's own sequence (logo, intro, title menu MAIN from
the language file); Escape in MAIN opens the recomp menu (see above). A native
start screen with our own logo is not implemented, and the agreed direction is the
original look (the draft below is kept for reference only).

### Draft: native start screen

The start screen uses our own project logo and offers New game, Continue/Load,
Multiplayer, Settings, Help and Quit. Show New game, save or multiplayer entries
as unavailable with a short explanation until those systems are implemented.
Explain missing imported data and provide a path to installer guidance; do not
execute the original Windows installer or download game assets.

Settings share the same layout before and during a game. Show imported content
and installed sound sets through a readable status page, not private filesystem
details in the main player flow. A diagnostic view may offer technical details.

## During a game

Escape first dismisses the current modal dialog or cancels a pending UI selection
where that is allowed. Otherwise it opens the pause overlay; pressing Escape
again returns to the game. Do not let the held key immediately close and reopen it.
The controller's Start (Menu) button reaches it; View/Back opens the original
RIGHTBTN menu on the map instead (docs/formats.md "Recomp pad layer").

Draft entries (implemented: Resume as Weiterspielen, Audio, Graphics as Grafik,
Controls as Steuerung, Quit as Rallye beenden; the others are not):

| Entry | Purpose / behavior |
| --- | --- |
| Resume | Close the overlay and restore the previous UI focus. |
| Audio | Master volume, music / effects / speech levels (see above), music and effect switches and installed Ogg sound-set selection. |
| Graphics | Window/fullscreen, scaling, interface scale and optional installed effects. |
| Controls | Controller bindings (keyboard keys stay fixed), reset defaults and visible focus navigation. |
| Accessibility | Reduced motion, color-independent field markers and readable text options. |
| Help | Controls, contextual rules explanations and the financial/event history. |
| Save / Load | Not in the recomp menu (user decision): the original MAIN1 and title menus save and load. |
| Multiplayer | Connection state and a pause request/resume action when networking exists. |
| Return to menu/lobby | Show the impact on the current session and protect unsaved progress. |
| Quit | Clear exit action; warn about unsaved progress when there is any. |

Keep renderer APIs, source addresses, decoder settings and developer tools out of
the normal menu. Put a developer overlay behind a separate explicit switch.

## Pause and network behavior

In single-player, an agreed simulation pause stops rule deadlines and AI progress.
The player can navigate settings and choose a separate audio pause policy without
the music clock driving game rules. Reproduce original activation behavior where
appropriate, while allowing an explicit local "music while paused" preference.

In multiplayer, opening a client's settings must not pause every player or
silently suspend the authoritative turn deadline. Offer a separate pause request
whose approval and state are handled by the host according to the agreed session
policy. Show clearly whether only the local menu is open or the session is paused.
Changing local volume, sound set, scaling or effects is not a shared rule change.
Rule settings and loading a saved game belong to an authoritative session flow.

## Music-pack choice

Offer an "Audio / Soundtrack" choice for installed complete packs: CD recordings
with documented rendered gaps, a GM rendering, or another compatible supplied
sound set. See [music research](music-research.md). A menu label must describe the
actual rendering; do not label a generic bank as authentic Roland hardware.

The game consumes local Ogg files for all packs. Missing cues, a partial extracted
intro or an absent render bank must be visible as incomplete; do not silently
enable a pack that leaves original music events without assets. Changing packs
should happen at a cue boundary until timeline mappings have been verified.

## Verification targets when implemented

- Open/close with keyboard and controller; preserve focus and pending selections.
- Verify single-player pause and multiplayer local-menu behavior separately.
- Distinguish successful cue completion from stop, pause and pack changes.
- Persist local preferences without changing rule state or network ownership.
- Keep unavailable entries understandable and confirm actions that discard progress.
