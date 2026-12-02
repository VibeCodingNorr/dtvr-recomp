// SPDX-License-Identifier: GPL-3.0-only
// The new-game choice (no SDL). RECOMP ADDITION, not in rally.exe (user decision
// 2026-12-02): "Neues Spiel" (WM_COMMAND 1020 of the title's menu MAIN, seg4:0DA9(0) ->
// PLAYER in rally.exe) first asks "Einzelspieler" / "Mehrspieler" in a window drawn like the
// title's menu window MENU (src/menu_view.hpp), with our own items (no menu resource of the
// language file). Einzelspieler, focused first, opens PLAYER as rally.exe does; "Zurück"
// (user decision 2026-12-02) leads back to the title as Escape does; Mehrspieler
// shows "Spiel eröffnen" (PLAYER as the host's lobby, src/player_lobby.hpp), "Spiel
// beitreten" (PLAYER as the joiner's window) and "Zurück". Escape / Backspace: on the first level
// back to the title as cancelling PLAYER does, on the second the first level ("Zurück" is on
// both levels the checked item MENU's Escape chooses, seg5:543D).
#pragma once

#include "ne_strings.hpp"

#include <string>
#include <vector>

namespace dtvr::new_game_choice {

// The MenuView names of the two levels (no menu resources of rally_<x>.dat).
inline const std::string kFirstName = "RECOMP_NEWGAME";
inline const std::string kMultiName = "RECOMP_MULTIPLAYER";

// Our command ids, outside rally.exe's (its menus use 1020-1066).
enum Id : int { kSingle = 0x7E01, kMulti, kHost, kJoin, kBack, kBackToTitle };

enum class Action { None, Single, ShowMulti, Host, Join, ShowFirst, Title };

bool isChoice(const std::string& menuName);
// The items of a level, texts in Windows-1252 as MenuView draws menu resources.
std::vector<NeMenuItem> items(bool multiplayer, bool english);
// A chosen item's id; None for other ids.
Action choose(int id);
// Escape / Backspace in the level `menuName`.
Action escape(const std::string& menuName);

} // namespace dtvr::new_game_choice
