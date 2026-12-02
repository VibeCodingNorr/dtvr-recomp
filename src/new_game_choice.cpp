// SPDX-License-Identifier: GPL-3.0-only
#include "new_game_choice.hpp"

namespace dtvr::new_game_choice {

namespace {

constexpr uint16_t kChecked = 0x08; // MF_CHECKED: the item MENU's Escape chooses (seg5:543D)

} // namespace

bool isChoice(const std::string& menuName) { return menuName == kFirstName || menuName == kMultiName; }

std::vector<NeMenuItem> items(bool multiplayer, bool english) {
    if (!multiplayer)
        return {{kSingle, 0, english ? "Single player" : "Einzelspieler"},
                {kMulti, 0, english ? "Multiplayer" : "Mehrspieler"},
                {kBackToTitle, kChecked, english ? "Back" : "Zur\xFC" "ck"}};
    return {{kHost, 0, english ? "Host a game" : "Spiel er\xF6" "ffnen"},
            {kJoin, 0, english ? "Join a game" : "Spiel beitreten"},
            {kBack, kChecked, english ? "Back" : "Zur\xFC" "ck"}};
}

Action choose(int id) {
    switch (id) {
    case kSingle: return Action::Single;
    case kMulti: return Action::ShowMulti;
    case kHost: return Action::Host;
    case kJoin: return Action::Join;
    case kBack: return Action::ShowFirst;
    case kBackToTitle: return Action::Title;
    default: return Action::None;
    }
}

Action escape(const std::string& menuName) {
    if (menuName == kFirstName) return Action::Title;
    if (menuName == kMultiName) return Action::ShowFirst;
    return Action::None;
}

} // namespace dtvr::new_game_choice
