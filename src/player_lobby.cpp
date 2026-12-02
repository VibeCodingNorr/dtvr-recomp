// SPDX-License-Identifier: GPL-3.0-only
#include "player_lobby.hpp"

namespace dtvr::player_lobby {

namespace {

bool seated(const LobbyHost& host, int peer) {
    for (const LobbySlot& s : host.slots())
        if (s.kind == LobbySlotKind::Remote && s.peer == peer) return true;
    return false;
}

std::string who(const LobbyHost::Peer& p) { return p.name.empty() ? "#" + std::to_string(p.peer) : p.name; }

} // namespace

void seat(LobbyHost& host, const std::array<uint8_t, kPlayerSlots>& status) {
    for (int s = 0; s < kPlayerSlots; ++s) {
        const uint8_t v = status[size_t(s)];
        host.setSlot(s, v == 1 ? LobbySlotKind::HostHuman : v == 2 ? LobbySlotKind::Computer : LobbySlotKind::Open);
    }
}

std::vector<const LobbyHost::Peer*> unseated(const LobbyHost& host) {
    std::vector<const LobbyHost::Peer*> out;
    for (const LobbyHost::Peer& p : host.peers())
        if (p.state == LobbyHost::Peer::State::Joined && !seated(host, p.peer)) out.push_back(&p);
    return out;
}

const LobbyHost::Peer* waiting(const LobbyHost& host) {
    for (const LobbyHost::Peer& p : host.peers())
        if (p.state == LobbyHost::Peer::State::AwaitingApproval) return &p;
    return nullptr;
}

int seatAccepted(LobbyHost& host, int peer) {
    bool joined = false;
    for (const LobbyHost::Peer& p : host.peers())
        joined = joined || (p.peer == peer && p.state == LobbyHost::Peer::State::Joined);
    if (!joined || seated(host, peer)) return -1;
    if (host.resumed()) { // a reopened game: the waiting slot saved under his name, else he waits
        std::string name;
        for (const LobbyHost::Peer& p : host.peers())
            if (p.peer == peer) name = p.name;
        const int s = host.waitingSlotFor(name);
        return s >= 0 && host.setSlot(s, LobbySlotKind::Remote, peer) ? s : -1;
    }
    for (int s = 0; s < kPlayerSlots; ++s)
        if (host.slots()[size_t(s)].kind == LobbySlotKind::Open)
            return host.setSlot(s, LobbySlotKind::Remote, peer) ? s : -1;
    return -1;
}

LobbySlotKind cycle(LobbyHost& host, int slot) {
    if (slot < 0 || slot >= kPlayerSlots) return LobbySlotKind::Open;
    const LobbySlot now = host.slots()[size_t(slot)];
    // The next confirmed joiner without a slot, in join order after `after` (0: the first).
    const auto next = [&](int after) -> int {
        bool passed = after == 0;
        for (const LobbyHost::Peer& p : host.peers()) {
            if (p.peer == after) { passed = true; continue; }
            if (passed && p.state == LobbyHost::Peer::State::Joined && !seated(host, p.peer)) return p.peer;
        }
        return 0;
    };
    if (host.resumed()) { // a reopened game: only a saved network player's slot moves
        if (host.savedSeat(slot).empty()) return now.kind; // fixed by the save
        switch (now.kind) { // waiting -> a confirmed joiner -> the host's human -> computer -> waiting
        case LobbySlotKind::Waiting:
            if (const int peer = next(0)) host.setSlot(slot, LobbySlotKind::Remote, peer);
            else host.setSlot(slot, LobbySlotKind::HostHuman);
            break;
        case LobbySlotKind::HostHuman: host.setSlot(slot, LobbySlotKind::Computer); break;
        case LobbySlotKind::Computer: host.setSlot(slot, LobbySlotKind::Waiting); break;
        default: break; // Remote: the removal question (game window); Open never
        }
        return host.slots()[size_t(slot)].kind;
    }
    switch (now.kind) {
    case LobbySlotKind::Waiting: break; // only in a reopened game
    case LobbySlotKind::Open: host.setSlot(slot, LobbySlotKind::HostHuman); break;
    case LobbySlotKind::HostHuman: host.setSlot(slot, LobbySlotKind::Computer); break;
    case LobbySlotKind::Computer:
        if (const int peer = next(0)) host.setSlot(slot, LobbySlotKind::Remote, peer);
        else host.setSlot(slot, LobbySlotKind::Open);
        break;
    case LobbySlotKind::Remote: break; // the removal question instead (game window)
    }
    return host.slots()[size_t(slot)].kind;
}

void syncNames(LobbyHost& host, const std::array<std::string, kPlayerSlots>& fields) {
    for (int s = 0; s < kPlayerSlots; ++s) host.setDriverName(s, fields[size_t(s)]);
}

std::array<std::string, kPlayerSlots> gameNames(const LobbyHost& host, const std::array<std::string, kPlayerSlots>& fields) {
    std::array<std::string, kPlayerSlots> names = fields;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const LobbySlot& slot = host.slots()[size_t(s)];
        if (slot.kind == LobbySlotKind::Remote && !slot.name.empty()) names[size_t(s)] = slot.name;
    }
    return names;
}

PlayerHostView view(const LobbyHost& host, bool english) {
    PlayerHostView v;
    v.active = true;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const LobbySlot& slot = host.slots()[size_t(s)];
        v.pictures[size_t(s)] = slot.kind == LobbySlotKind::Open ? 0 : slot.kind == LobbySlotKind::Computer ? 2 : 1;
        v.network[size_t(s)] = slot.kind == LobbySlotKind::Remote || slot.kind == LobbySlotKind::Waiting;
        if (slot.kind == LobbySlotKind::Remote) {
            std::string name = "#" + std::to_string(slot.peer);
            for (const LobbyHost::Peer& p : host.peers())
                if (p.peer == slot.peer) name = who(p);
            v.remote[size_t(s)] = name;
        } else if (slot.kind == LobbySlotKind::Waiting) {
            v.remote[size_t(s)] = (english ? "waiting for " : "wartet auf ") + lanPrintable(slot.name);
        }
    }
    v.canStart = host.canStart();
    const std::string port = std::to_string(host.port());
    v.status = english ? "Hosting on port " + port + " (recomp). Stop closes the game."
                       : "Spiel eröffnet an Port " + port + " (Ergänzung). Stop schließt es.";
    const auto free = unseated(host);
    std::string waits;
    for (const LobbySlot& slot : host.slots())
        if (slot.kind == LobbySlotKind::Waiting) waits += (waits.empty() ? "" : ", ") + lanPrintable(slot.name);
    if (host.resumed())
        v.status = english ? "Reopened game on port " + port + " (recomp). Stop closes it."
                           : "Fortgesetztes Spiel an Port " + port + " (Ergänzung). Stop schließt es.";
    if (!free.empty()) {
        std::string list;
        for (const LobbyHost::Peer* p : free) list += (list.empty() ? "" : ", ") + who(*p);
        v.info = (english ? "Without a driver: " : "Ohne Fahrer: ") + list
                 + (english ? ". A driver's button gives him one." : ". Eine Fahrer-Taste gibt ihm einen.");
    } else if (!waits.empty()) {
        v.info = (english ? "Waiting for " : "Wartet auf ") + waits
                 + (english ? " (their drivers: also computer or you)." : " (Fahrer-Taste: auch Computer oder du).");
    } else {
        v.info = english ? "Waiting for players. Drivers: also network players."
                         : "Warte auf Mitspieler. Fahrer-Tasten: auch Netzspieler.";
    }
    return v;
}

std::optional<LobbyDialog> LobbyDialogs::nextQuestion(const LobbyHost& host, bool english) {
    if (asked_ != 0) return std::nullopt;
    const LobbyHost::Peer* p = waiting(host);
    if (!p) return std::nullopt;
    asked_ = p->peer;
    return LobbyDialog{true, p->peer,
                       who(*p) + (english ? " wants to join. Accept?" : " möchte beitreten. Annehmen?")};
}

bool LobbyDialogs::askedGone(const LobbyHost& host) const {
    if (asked_ == 0) return false;
    for (const LobbyHost::Peer& p : host.peers())
        if (p.peer == asked_) return p.state != LobbyHost::Peer::State::AwaitingApproval;
    return true;
}

std::vector<LobbyDialog> LobbyDialogs::hostEvents(const std::vector<LobbyEvent>& events) {
    std::vector<LobbyDialog> out;
    for (const LobbyEvent& e : events) out.push_back(LobbyDialog{false, e.peer, e.text});
    return out;
}

std::optional<LobbyDialog> LobbyDialogs::removeQuestion(const LobbyHost& host, int slot, bool english) {
    if (slot < 0 || slot >= kPlayerSlots || removing_ != 0) return std::nullopt;
    const LobbySlot& s = host.slots()[size_t(slot)];
    if (s.kind != LobbySlotKind::Remote) return std::nullopt;
    std::string name = "#" + std::to_string(s.peer);
    for (const LobbyHost::Peer& p : host.peers())
        if (p.peer == s.peer) name = who(p);
    removing_ = s.peer;
    LobbyDialog d{true, s.peer, english ? "Remove player " + name + "?" : "Soll Mitspieler " + name + " entfernt werden?"};
    d.drago = true; // Dr. Drago's portrait as in the refusal (seg2:BAB5)
    return d;
}

bool LobbyDialogs::removeGone(const LobbyHost& host) const {
    if (removing_ == 0) return false;
    for (const LobbyHost::Peer& p : host.peers())
        if (p.peer == removing_) return false;
    return true;
}

std::optional<LobbyDialog> LobbyDialogs::clientEnd(const LobbyClient* client, int serial, bool english) {
    if (!client || serial == reported_) return std::nullopt;
    const LobbyClient::State s = client->state();
    if (s != LobbyClient::State::Refused && s != LobbyClient::State::Lost) return std::nullopt;
    reported_ = serial;
    if (s == LobbyClient::State::Refused) { // user decision 2026-12-02: Dr. Drago tells it
        // Removed after he had joined: the host's words alone ("Der Gastgeber hat dich entfernt.").
        LobbyDialog refused = notice(client->wasJoined() ? client->reason()
                                     : (english ? "Join refused: " : "Beitritt abgelehnt: ") + client->reason());
        refused.drago = true;
        return refused;
    }
    if (!client->everConnected()) // the connection was never made
        return notice((english ? "Could not connect to the host: " : "Keine Verbindung zum Gastgeber möglich: ")
                      + client->reason());
    return notice((english ? "The connection to the host has ended: " : "Die Verbindung zum Gastgeber ist beendet: ")
                  + client->reason());
}

PlayerClientView clientView(const LobbyClient* client, bool english) {
    PlayerClientView v;
    v.active = true;
    using S = LobbyClient::State;
    const S state = client ? client->state() : S::Lost;
    if (!client || state == S::Refused || state == S::Lost)
        return v; // a refusal or a lost connection is a message (LobbyDialogs::clientEnd)
    v.connected = true;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const LobbySlot& slot = client->lobby().slots[size_t(s)];
        v.pictures[size_t(s)] = slot.kind == LobbySlotKind::Open ? 0 : slot.kind == LobbySlotKind::Computer ? 2 : 1;
        v.network[size_t(s)] = slot.kind == LobbySlotKind::Remote || slot.kind == LobbySlotKind::Waiting;
        if (slot.kind == LobbySlotKind::Waiting) { // a reopened game's saved player
            v.names[size_t(s)] = (english ? "waiting: " : "wartet: ") + lanPrintable(slot.name);
            continue;
        }
        v.selectable[size_t(s)] = state == S::Joined && !client->lobby().resumed && !v.network[size_t(s)]
                                  && (slot.kind == LobbySlotKind::Open || slot.kind == LobbySlotKind::Computer);
        if (slot.kind != LobbySlotKind::Open) v.names[size_t(s)] = slot.name;
        if (slot.kind == LobbySlotKind::Remote && slot.peer == client->peer() && client->peer() > 0) {
            v.ownSlot = s;
            v.names[size_t(s)] += english ? " (you)" : " (du)";
        }
    }
    v.status = english ? "Joining a game (recomp). Stop leaves." : "Spiel beitreten (Ergänzung). Stop verlässt es.";
    switch (state) {
    case S::Connecting: v.info = english ? "Connecting ..." : "Verbinde ..."; break;
    case S::WaitingApproval: v.info = english ? "Waiting for the host to accept you." : "Warte auf die Zusage des Gastgebers."; break;
    case S::Joined:
        v.info = english ? "Joined. The host assigns the drivers and starts." : "Beigetreten. Der Gastgeber verteilt die Fahrer und startet.";
        break;
    case S::Started: v.info = english ? "The game starts." : "Das Spiel beginnt."; break;
    case S::Refused: case S::Lost: break;
    }
    return v;
}

} // namespace dtvr::player_lobby
