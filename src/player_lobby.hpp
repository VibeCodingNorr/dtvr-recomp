// SPDX-License-Identifier: GPL-3.0-only
// The player setup PLAYER as the host's network lobby (no SDL). RECOMP ADDITION, not in
// rally.exe (user decision 2026-12-02; docs/architecture.md "Stand B3"): "Mehrspieler ›
// Spiel eröffnen" of the new-game choice (src/new_game_choice.hpp) opens PLAYER with a
// LobbyHost (src/lobby.hpp); while it runs the drivers' buttons choose who plays a slot, with a
// fourth state, a network player, after the original three (seg1:0A79: 0 -> 1 -> 2 -> 0,
// unchanged outside host mode). The rules of that mode live here; src/setup_view.cpp draws
// them and src/game_window_setup.cpp connects them to the game window. "Spiel beitreten"
// opens PLAYER as the joiner's window (PlayerClientView below).
#pragma once

#include "lan_discovery.hpp"
#include "lobby.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dtvr {

// What the recomp strip and the drivers of PLAYER show while it is the host's lobby.
struct PlayerHostView {
    bool active = false;
    std::array<uint8_t, kPlayerSlots> pictures{};  // PLAYER's status picture: 0 off, 1 human, 2 computer
    std::array<bool, kPlayerSlots> network{};      // a network player (human picture + our marker)
    std::array<std::string, kPlayerSlots> remote;  // the network player's name (read-only field)
    bool canStart = false;
    std::string status;                            // the strip's line: port, Stop closes
    std::string info;                              // the joiners without a driver, or how to wait
};

// What PLAYER shows while it is the joiner's window (client mode, recomp), after the join
// dialog connected: the host's assignment read-only and the client's state.
struct PlayerClientView {
    bool active = false;
    bool connected = false;                        // a connection runs: the host's drivers
    std::array<uint8_t, kPlayerSlots> pictures{};  // from the host's Lobby message
    std::array<bool, kPlayerSlots> network{};
    std::array<std::string, kPlayerSlots> names;   // the host's names, the own driver marked
    int ownSlot = -1;
    std::array<bool, kPlayerSlots> selectable{}; // recomp: a driver he may ask for (open or computer)
    std::string status, info;                      // the strip's two lines
};

namespace player_lobby {

// The dialogs of PLAYER as a lobby (recomp): the game's message window INFO (seg6:51EA)
// asks Yes / No (buttons 4, as the quit question seg4:0EDF) or tells (no buttons).
struct LobbyDialog {
    bool question = false;
    int peer = 0;      // the joiner asked about
    std::string text;
    // Dr. Drago's portrait bmp/<n>/qp.bmp instead of the showmaster, as his own messages
    // pass it to seg6:51EA ("%s\%d\qp.bmp", DS:3DEE pushed at seg2:BAB5): the refusal.
    bool drago = false;
};

// Host: one question per waiting joiner, one after another in join order; the open one is
// withdrawn when its joiner no longer waits (he left). Client: the end of a connection
// (refused, lost, closed by the host) once per connection.
class LobbyDialogs {
public:
    // The question for the first waiting joiner when none is open, else nothing.
    std::optional<LobbyDialog> nextQuestion(const LobbyHost& host, bool english);
    int asked() const { return asked_; }
    // The asked joiner no longer waits for an answer (left, or answered elsewhere).
    bool askedGone(const LobbyHost& host) const;
    void answered() { asked_ = 0; } // also when withdrawn
    // Messages for the host's user: a joiner left, a join was refused by the rules.
    static std::vector<LobbyDialog> hostEvents(const std::vector<LobbyEvent>& events);
    // The end of the client's connection number `serial`, once.
    std::optional<LobbyDialog> clientEnd(const LobbyClient* client, int serial, bool english);
    static LobbyDialog notice(const std::string& text) { return LobbyDialog{false, 0, text, false}; }
    // The host's question for the network player on `slot` (Dr. Drago's portrait): "Soll
    // Mitspieler <Name> entfernt werden?"; nothing for another slot. Remembered until
    // removeAnswered(); removeGone() when he left meanwhile.
    std::optional<LobbyDialog> removeQuestion(const LobbyHost& host, int slot, bool english);
    int removing() const { return removing_; }
    bool removeGone(const LobbyHost& host) const;
    void removeAnswered() { removing_ = 0; }
    // What the removed joiner hears.
    static std::string removedReason(bool english) {
        return english ? "The host has removed you." : "Der Gastgeber hat dich entfernt.";
    }

private:
    int asked_ = 0;
    int reported_ = -1;
    int removing_ = 0;
};

// Return in PLAYER (no SDL, so it can be tested): rally.exe starts from anywhere that can
// start (seg1:0C3B, also a name field's Return posted on, seg1:2190). RECOMP, the network
// lobby (user decision 2026-12-02): only with the star focused, never from a name field.
inline bool returnStarts(bool networkLobby, bool inField, bool starFocused, bool startable) {
    if (!startable) return false;
    if (!networkLobby) return true;
    return !inField && starFocused;
}

// The host's slots from PLAYER's status bytes (0 open, 1 the host's human, 2 computer).
void seat(LobbyHost& host, const std::array<uint8_t, kPlayerSlots>& status);

// A driver button in host mode: off -> human -> computer -> network player -> off. The
// network state takes the earliest confirmed joiner (join order) without a slot; without a
// free confirmed joiner it is skipped (computer -> off). A network player's driver does not
// cycle (user decision 2026-12-02): the game window asks whether he is to be removed
// (removeQuestion); cycle leaves it unchanged. Returns the new kind.
LobbySlotKind cycle(LobbyHost& host, int slot);

// A joiner the host's user accepted (Ja) gets the first driver that is off (slot order 0-7)
// as a network player (user decision 2026-12-02); -1 when no driver is off or he is not a
// confirmed joiner without a driver (he then waits for a driver button).
int seatAccepted(LobbyHost& host, int peer);

// The confirmed joiners (in join order) that have no slot yet.
std::vector<const LobbyHost::Peer*> unseated(const LobbyHost& host);

// The first joiner (join order) whose Hello matched and who waits for the host's answer.
const LobbyHost::Peer* waiting(const LobbyHost& host);

// The names of the slots other than network players' (PLAYER's fields) go to the lobby.
void syncNames(LobbyHost& host, const std::array<std::string, kPlayerSlots>& fields);

// The names of the new game: the fields, a network player's slot his own name.
std::array<std::string, kPlayerSlots> gameNames(const LobbyHost& host, const std::array<std::string, kPlayerSlots>& fields);

// The view of the strip and the drivers.
PlayerHostView view(const LobbyHost& host, bool english);

// The client mode's view; `client` null before the first connection.
PlayerClientView clientView(const LobbyClient* client, bool english);

} // namespace player_lobby
} // namespace dtvr
