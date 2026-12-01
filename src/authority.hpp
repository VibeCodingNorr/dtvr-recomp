// SPDX-License-Identifier: GPL-3.0-only
// The authority over one game (no SDL; docs/architecture.md "Multiplayer", stage A1).
//
// It wraps the Game the presentation owns, keeps which controller owns each player slot
// and checks every Command before it calls the Game method the window calls today:
// session, duplicate id, expected revision, sender = owner of the slot that acts (the
// host's client alone for Mitspieler, the takeover and the demo end: user decision
// 2026-12-01), a human slot not driven by the computer, the phase and the arguments. An
// accepted command increases the revision by one. The rules are unchanged: an accepted
// command makes the same call as the window, and every rejection happens where that call
// would have done nothing (tests/authority_test.cpp compares both paths with the save
// codec and the viewer log Game::messages).
#pragma once

#include "command.hpp"
#include "game.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <utility>

namespace dtvr {

enum class Controller : uint8_t { Open, LocalHuman, RemoteHuman, Computer };
struct SlotControl {
    Controller controller = Controller::Open;
    int client = -1; // the owning connection; kHostClient for local humans and computers
};

enum class Rejection : uint8_t {
    None,
    WrongSession,  // Command::session is not this game's
    Duplicate,     // the (client, id) pair was processed before (the first answer is returned)
    OldId,         // the id is not above the client's last one and no longer remembered
    HostOnly,      // only the host's client may send it (Mitspieler, takeover, demo end)
    StaleRevision, // Command::expectedRevision is not the current revision
    BadSlot,       // Command::slot is not a player slot
    NotYourTurn,   // the slot is not the one that acts now
    NotOwner,      // the slot belongs to another client or controller
    ComputerTurn,  // the acting slot is driven by the computer (seg1:00D2 drops the input)
    WrongPhase,    // the command does not apply in the game's current state
    BadArgument,   // an argument is out of range
    RefusedByRules // the Game method refused it and changed nothing
};
const char* rejectionName(Rejection r);

struct CommandResult {
    bool accepted = false;
    Rejection reason = Rejection::None;
    // Accepted: the revision this command produced. Rejected: the current revision.
    uint64_t revision = 0;
    // Accepted: the Game method's return value. Some methods change the state while they
    // return false (a stop at a barrier, the blocked cards' text, a forced sale opening).
    bool ruleResult = false;
    bool duplicate = false; // repeated id: the fields above are the first answer's
};

class Authority {
public:
    // Controllers start from the game's slots: humans local, computers on this machine.
    Authority(Game& game, uint32_t session);

    uint32_t session() const { return session_; }
    uint64_t revision() const { return revision_; }
    const Game& game() const { return game_; }
    // Stage A1: the clock steps (finishSpin, risikoTick, computerAdvance, ...) still call
    // the game directly through this; they do not count as revisions yet (stage A3).
    Game& clockGame() { return game_; }

    const SlotControl& control(int slot) const { return controls_[size_t(slot & 7)]; }
    // A human slot handed to a remote client (> kHostClient) or back to this machine.
    bool assignRemote(int slot, int client);
    bool assignLocal(int slot);
    // Rebuilds the table from the game (after a new game or a load); the revision stays.
    void resetControls();

    CommandResult submit(const Command& command);

    // The slot whose owner may send `kind` now: DS:94E2 (Game::escapePlayer, the current
    // player or STAT's player).
    static int actingSlot(const Game& game);
    // The phase and argument checks alone (None when the command may be applied).
    static Rejection legality(const Game& game, const Command& command);
    // The Game call of a command, without any check: the window's call. Used by submit and,
    // until stage A3, by the computer's replays in the original windows (LocalInput).
    static bool invoke(Game& game, const Command& command);

    // Ids per client increase; the answers of the last kRememberedIds are kept for repeats.
    static constexpr size_t kRememberedIds = 64;

private:
    struct ClientLog {
        uint64_t highest = 0;
        std::deque<std::pair<uint64_t, CommandResult>> recent;
    };
    Rejection senderCheck(const Command& command) const;
    void afterAccepted(const Command& command);
    void remember(ClientLog& log, uint64_t id, const CommandResult& result);

    Game& game_;
    uint32_t session_;
    uint64_t revision_ = 0;
    std::array<SlotControl, kPlayerSlots> controls_{};
    std::map<int, ClientLog> clients_;
};

} // namespace dtvr
