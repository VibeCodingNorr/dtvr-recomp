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
    switch (now.kind) {
    case LobbySlotKind::Open: host.setSlot(slot, LobbySlotKind::HostHuman); break;
    case LobbySlotKind::HostHuman: host.setSlot(slot, LobbySlotKind::Computer); break;
    case LobbySlotKind::Computer:
        if (const int peer = next(0)) host.setSlot(slot, LobbySlotKind::Remote, peer);
        else host.setSlot(slot, LobbySlotKind::Open);
        break;
    case LobbySlotKind::Remote:
        if (const int peer = next(now.peer)) host.setSlot(slot, LobbySlotKind::Remote, peer);
        else host.setSlot(slot, LobbySlotKind::Open);
        break;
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

PlayerHostView view(const LobbyHost& host, bool english, const std::string& latestNote) {
    PlayerHostView v;
    v.active = true;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const LobbySlot& slot = host.slots()[size_t(s)];
        v.pictures[size_t(s)] = slot.kind == LobbySlotKind::Open ? 0 : slot.kind == LobbySlotKind::Computer ? 2 : 1;
        v.network[size_t(s)] = slot.kind == LobbySlotKind::Remote;
        if (v.network[size_t(s)]) {
            std::string name = "#" + std::to_string(slot.peer);
            for (const LobbyHost::Peer& p : host.peers())
                if (p.peer == slot.peer) name = who(p);
            v.remote[size_t(s)] = name;
        }
    }
    v.canStart = host.canStart();
    const std::string port = std::to_string(host.port());
    v.status = english ? "Hosting on port " + port + " (recomp). Stop closes the game."
                       : "Spiel eröffnet an Port " + port + " (Ergänzung). Stop schließt es.";
    if (const LobbyHost::Peer* p = waiting(host)) {
        v.waitingPeer = p->peer;
        v.waiting = who(*p) + (english ? " wants to join:" : " möchte beitreten:");
    }
    v.accept = english ? "Accept" : "Annehmen";
    v.refuse = english ? "Refuse" : "Ablehnen";
    const auto free = unseated(host);
    if (!free.empty()) {
        std::string list;
        for (const LobbyHost::Peer* p : free) list += (list.empty() ? "" : ", ") + who(*p);
        v.info = (english ? "Without a driver: " : "Ohne Fahrer: ") + list
                 + (english ? ". A driver's button gives him one." : ". Eine Fahrer-Taste gibt ihm einen.");
    } else if (!latestNote.empty()) {
        v.info = latestNote;
    } else {
        v.info = english ? "Waiting for players. Drivers: also network players."
                         : "Warte auf Mitspieler. Fahrer-Tasten: auch Netzspieler.";
    }
    return v;
}

} // namespace dtvr::player_lobby
