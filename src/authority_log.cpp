// SPDX-License-Identifier: GPL-3.0-only
// The authority's log and snapshot (stage A4, docs/architecture.md "Stand A4").
#include "authority.hpp"

#include "snapshot.hpp"

#include <sstream>

namespace dtvr {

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

bool Authority::restore(const std::string& text, std::string& error) {
    std::istringstream in(text);
    std::string head, controls;
    if (!std::getline(in, head) || !std::getline(in, controls)) {
        error = "Authority-Snapshot unvollstaendig";
        return false;
    }
    std::istringstream h(head), c(controls);
    std::string word;
    int version = 0;
    uint32_t session = 0;
    uint64_t revision = 0, events = 0;
    if (!(h >> word >> version >> session >> revision >> events) || word != "authority" || version != 1
        || session != session_) {
        error = "Authority-Snapshot: Kopf oder Sitzung passt nicht";
        return false;
    }
    std::array<SlotControl, kPlayerSlots> table{};
    c >> word;
    if (word != "controls") {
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
    const std::string rest = text.substr(head.size() + controls.size() + 2);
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
