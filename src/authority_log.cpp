// SPDX-License-Identifier: GPL-3.0-only
// The authority's log and snapshot (stage A4, docs/architecture.md "Stand A4").
#include "authority.hpp"

#include "snapshot.hpp"

#include <sstream>

namespace dtvr {

// Only the game: the slot table's changes by SwitchDriver / TakeOverComputer are not
// replayed (a replay compares game states; restore() takes the table with the snapshot).
bool Authority::replay(Game& game, const LogEntry& e) {
    switch (e.type) {
    case LogEntry::Type::Command: return invoke(game, e.command);
    case LogEntry::Type::Clock: invokeClock(game, e.step); return true;
    case LogEntry::Type::Rule: return applyRule(game, e.rule, e.value);
    }
    return false;
}

std::string Authority::snapshot() const {
    std::ostringstream o;
    o << "authority 1 " << session_ << ' ' << revision_ << ' ' << clockEvents_ << '\n';
    o << "controls";
    for (const SlotControl& c : controls_) o << ' ' << int(c.controller) << ' ' << c.client;
    o << '\n' << SnapshotCodec::encode(game_);
    return o.str();
}

namespace {

// The slot table fits the game: an empty slot is Open, a computer's (status 2) the host's
// Computer, a human's (status 1, or a Steuerlos driver's saved 1) a local human of the host
// or a remote human of another client.
bool tableFits(const Game& g, const std::array<SlotControl, kPlayerSlots>& table) {
    for (int p = 0; p < kPlayerSlots; ++p) {
        int status = g.players()[size_t(p)].status;
        if (p == g.currentPlayer() && g.steerlessSavedStatus() != 0) status = g.steerlessSavedStatus();
        const SlotControl& c = table[size_t(p)];
        const bool ok = status == 0   ? c.controller == Controller::Open
                        : status == 2 ? c.controller == Controller::Computer && c.client == kHostClient
                                      : (c.controller == Controller::LocalHuman && c.client == kHostClient)
                                            || (c.controller == Controller::RemoteHuman && c.client > kHostClient
                                                && c.client <= 255);
        if (!ok) return false;
    }
    return true;
}

} // namespace

bool Authority::restore(const std::string& text, std::string& error) {
    // Two header lines, each ended by a newline, then the game's snapshot.
    const size_t first = text.find('\n');
    const size_t second = first == std::string::npos ? std::string::npos : text.find('\n', first + 1);
    if (second == std::string::npos) {
        error = "Authority-Snapshot unvollstaendig";
        return false;
    }
    std::istringstream h(text.substr(0, first)), c(text.substr(first + 1, second - first - 1));
    std::string word;
    int version = 0;
    uint32_t session = 0;
    uint64_t revision = 0, events = 0;
    if (!(h >> word >> version >> session >> revision >> events) || word != "authority" || version != 1
        || session != session_ || (h >> word)) {
        error = "Authority-Snapshot: Kopf oder Sitzung passt nicht";
        return false;
    }
    std::array<SlotControl, kPlayerSlots> table{};
    if (!(c >> word) || word != "controls") {
        error = "Authority-Snapshot: Slots fehlen";
        return false;
    }
    for (SlotControl& s : table) {
        int controller = 0;
        if (!(c >> controller >> s.client) || controller < 0 || controller > int(Controller::Computer)) {
            error = "Authority-Snapshot: Slots ungueltig";
            return false;
        }
        s.controller = Controller(controller);
    }
    if (c >> word) {
        error = "Authority-Snapshot: Slots ungueltig";
        return false;
    }
    const std::string rest = text.substr(second + 1);
    Game probe(game_); // the table is checked against the snapshot's game before anything changes
    if (!SnapshotCodec::decode(probe, rest, error)) return false;
    if (!tableFits(probe, table)) {
        error = "Authority-Snapshot: Slots passen nicht zum Spiel";
        return false;
    }
    if (!SnapshotCodec::decode(game_, rest, error)) return false;
    revision_ = revision;
    clockEvents_ = events;
    controls_ = table;
    readRules();
    clients_.clear();
    log_.clear();
    return true;
}

} // namespace dtvr
