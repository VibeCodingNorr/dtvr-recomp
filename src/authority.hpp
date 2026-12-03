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
#include <functional>
#include <map>
#include <utility>
#include <vector>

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
    NoHostView,    // a remote CancelRoll / PressReturn, but the host has no view to judge it
    StaleRevision, // Command::expectedRevision is not the current revision
    BadSlot,       // Command::slot is not a player slot
    NotYourTurn,   // the slot is not the one that acts now
    NotOwner,      // the slot belongs to another client or controller
    ComputerTurn,  // the acting slot is driven by the computer (seg1:00D2 drops the input)
    WrongPhase,    // the command does not apply in the game's current state
    BadArgument,   // an argument is out of range
    NetworkRule,   // a network game refuses it (recomp: no takeover, no Mitspieler, fixed rules)
    RefusedByRules // the Game method refused it and changed nothing (keep it last)
};
constexpr int kRejectionCount = int(Rejection::RefusedByRules) + 1;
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

// A session rule input (Authority::setRule).
enum class RuleKind : uint8_t { MapCanvas, TimeLimit, ComputerExtraCards, RandomEvents, Colorcycle };

// One entry of the authority's log (stage A4): what changed the game, in order. Replaying
// the entries on the snapshot taken before them gives the same game.
struct LogEntry {
    enum class Type : uint8_t { Command, Clock, Rule } type = Type::Command;
    Command command;        // Command: as applied (a remote sender's view values replaced)
    ClockStep step;         // Clock: a step that changed the game
    RuleKind rule = RuleKind::MapCanvas; // Rule
    int value = 0;
    uint64_t revision = 0;  // the revision it produced
};

// A host event of the clock (stage A3a).
struct ClockEvent {
    uint64_t id = 0;       // counts the clock events of this authority
    uint64_t revision = 0; // the revision after it (raised only when it changed the game)
    int result = 0;        // the Game call's result: 0 / 1, timeLimitSecond's sound or -1
    bool changed = true;   // false: the step found nothing to do (Authority::clock)
};

// The session's rule inputs that are not commands (stage A3a): the original canvas width
// whose map view Tschüss / Flugzeug avoid (seg2:46C8, Game::setMapCanvas), [Setup] TimeOut
// (DS:B5D6), the recomp extension ComputerExtraCards, random events and [Setup]
// Colorcycle (DS:B5DC). Locally they follow the settings as in rally.exe (TimeOut is
// read live, Colorcycle at OPTION's close); each change is a host event with a revision.
// A network game will fix them at its start (lobby, stage B); they are saved from A4 on.
struct SessionRules {
    int mapCanvas = 1024;
    bool timeLimit = false;
    bool computerExtraCards = false;
    bool randomEvents = true;
    bool colorcycle = true;
    bool operator==(const SessionRules& o) const {
        return mapCanvas == o.mapCanvas && timeLimit == o.timeLimit && computerExtraCards == o.computerExtraCards
               && randomEvents == o.randomEvents && colorcycle == o.colorcycle;
    }
    bool operator!=(const SessionRules& o) const { return !(*this == o); }
};

class Authority {
public:
    // Controllers start from the game's slots: humans local, computers on this machine.
    Authority(Game& game, uint32_t session);

    uint32_t session() const { return session_; }
    uint64_t revision() const { return revision_; }
    const Game& game() const { return game_; }
    // The host's clock (authority_clock.cpp): one clock step on the Game, a host event that
    // raises the revision when it changed the game (a waiting computerAdvance per frame does
    // not). The same call, in the same order, as the window made before.
    ClockEvent clock(const ClockStep& step);
    ClockEvent clock(ClockKind kind) { return clock(ClockStep{kind, CommandKind::Roll, 0, -1}); }
    uint64_t clockEvents() const { return clockEvents_; }

    // Session rules (authority_clock.cpp). Each setter makes the Game setter's call; a
    // changed record raises the revision. setColorcycle always does (seg5:186A runs again).
    const SessionRules& rules() const { return rules_; }
    bool setRule(RuleKind kind, int value);
    bool setMapCanvas(int width) { return setRule(RuleKind::MapCanvas, width); }
    void setTimeLimit(bool on) { setRule(RuleKind::TimeLimit, on); }
    void setComputerExtraCards(bool on) { setRule(RuleKind::ComputerExtraCards, on); }
    void setRandomEvents(bool on) { setRule(RuleKind::RandomEvents, on); }
    void setColorcycle(bool on) { setRule(RuleKind::Colorcycle, on); }

    // The log of accepted commands, changing clock steps and rule changes (stage A4,
    // authority_log.cpp). Off by default; a host that keeps a session record turns it on.
    void setLogging(bool on) { logging_ = on; }
    const std::vector<LogEntry>& log() const { return log_; }
    void clearLog() { log_.clear(); }
    // An entry's Game call, without checks (the replay of a log).
    static bool replay(Game& game, const LogEntry& entry);
    // The authority's state: session, revision, clock events, slot table and the game's
    // snapshot (src/snapshot.hpp). restore() takes it back on a game built on the same
    // board; the duplicate-id windows and the log start empty.
    std::string snapshot() const;
    bool restore(const std::string& text, std::string& error);
    // The record from the game (after a new game or a load, which carry their own values).
    void readRules();

    const SlotControl& control(int slot) const { return controls_[size_t(slot & 7)]; }
    // A human slot handed to a remote client (> kHostClient) or back to this machine.
    bool assignRemote(int slot, int client);
    bool assignLocal(int slot);
    // A human slot whose client is gone, handed to a computer by the host's decision
    // (stage B4): the status byte 2 (Game::setComputer) and the host's Computer.
    bool assignComputer(int slot);
    // Rebuilds the table and the rules record from the game (after a new game or a load);
    // the revision stays.
    void resetControls();

    CommandResult submit(const Command& command);

    // RECOMP, a network game (user decision 2026-12-02, docs/architecture.md "Network game:
    // no cheats"): from its start the host's authority refuses what would change the game's
    // outcome without being a session rule agreed at the start: Mitspieler (SwitchDriver),
    // the takeover of a computer (seg1:01D7) and the demo end (NetworkRule), and every rule
    // change (setRule returns false; the rules are those of the start).
    void setNetworkGame(bool on) { network_ = on; }
    bool networkGame() const { return network_; }

    // The host's own presentation (stage A3b). CancelRoll.a (the reels drawn: the lever's
    // callback seg2:7671 had set them turning, one draw of the generator) and
    // PressReturn.a (the vehicle on the cell grid, seg2:2C0F) are views of the slot window
    // and the drawn vehicle. Since round mp-net-hotseat the owner's window decides them: a
    // remote sender's values are kept (the views stay for the host's own use; NoHostView is
    // no longer given). Local commands keep their values.
    void setHostView(std::function<bool()> reelsDrawn, std::function<bool()> aligned) {
        reelsDrawn_ = std::move(reelsDrawn);
        aligned_ = std::move(aligned);
    }

    // The slot whose owner may send `kind` now: DS:94E2 (Game::escapePlayer, the current
    // player or STAT's player).
    static int actingSlot(const Game& game);
    // The phase and argument checks alone (None when the command may be applied).
    static Rejection legality(const Game& game, const Command& command);
    // The Game call of a command, without any check: the window's call. Used by submit and
    // by the clock's ComputerCall (a window's call for a computer, LocalInput).
    static bool invoke(Game& game, const Command& command);
    static int invokeClock(Game& game, const ClockStep& step);
    static bool applyRule(Game& game, RuleKind kind, int value);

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
    void record(const LogEntry& entry) {
        if (logging_) log_.push_back(entry);
    }

    Game& game_;
    uint32_t session_;
    uint64_t revision_ = 0;
    uint64_t clockEvents_ = 0;
    SessionRules rules_;
    std::function<bool()> reelsDrawn_, aligned_;
    bool logging_ = false;
    bool network_ = false;
    std::vector<LogEntry> log_;
    std::array<SlotControl, kPlayerSlots> controls_{};
    std::map<int, ClientLog> clients_;
};

} // namespace dtvr
