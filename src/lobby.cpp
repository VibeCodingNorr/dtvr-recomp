// SPDX-License-Identifier: GPL-3.0-only
#include "lobby.hpp"

#include <algorithm>

namespace dtvr {

namespace {

constexpr uint32_t kRefusalLingerMs = 500; // the refusal goes out before the connection ends

} // namespace

std::unique_ptr<LobbyHost> LobbyHost::open(uint16_t port, const HelloMessage& mine, const Board& board,
                                           const std::vector<Town>& towns,
                                           const std::array<std::string, kPlayerSlots>& names, std::string& error,
                                           const std::string& address, const NetOptions& options) {
    auto net = NetTransport::host(address, port, options, error);
    if (!net) return nullptr;
    return std::unique_ptr<LobbyHost>(new LobbyHost(std::move(net), mine, board, towns, names));
}

LobbyHost::LobbyHost(std::unique_ptr<NetTransport> net, const HelloMessage& mine, const Board& board,
                     const std::vector<Town>& towns, const std::array<std::string, kPlayerSlots>& names)
    : net_(std::move(net)), mine_(mine), board_(board), towns_(towns), names_(names) {
    // PLAYER's defaults ([Player] P0 = 1, P1 = 2): the host's driver and a computer.
    for (int s = 0; s < kPlayerSlots; ++s) slots_[size_t(s)].name = names_[size_t(s)];
    slots_[0].kind = LobbySlotKind::HostHuman;
    slots_[1].kind = LobbySlotKind::Computer;
}

LobbyHost::Peer* LobbyHost::find(int peer) {
    for (Peer& p : peers_)
        if (p.peer == peer) return &p;
    return nullptr;
}

void LobbyHost::send(int peer, const Message& m) { net_->send(peer, ProtocolCodec::encode(m)); }

std::vector<std::string> LobbyHost::takeNotes() {
    std::vector<std::string> out;
    out.swap(notes_);
    return out;
}

std::vector<LobbyEvent> LobbyHost::takeEvents() {
    std::vector<LobbyEvent> out;
    out.swap(events_);
    return out;
}

bool LobbyHost::startDiscovery(uint16_t udpPort, const std::string& programVersion, std::string& error,
                               const std::string& address) {
    programVersion_ = programVersion;
    discovery_ = LanResponder::open(udpPort, error, address);
    return discovery_ != nullptr;
}

LanAnswer LobbyHost::discoveryAnswer() const {
    LanAnswer a;
    a.protocol = mine_.protocol;
    a.rules = mine_.rules;
    a.saveFormat = mine_.saveFormat;
    a.exeSha256 = mine_.exeSha256;
    a.dataFingerprint = mine_.dataFingerprint;
    a.tcpPort = net_->port();
    a.resumed = resumed_ && !started_; // a reopened game: its waiting drivers count
    a.running = started_; // recomp (protocol 32): a running game, its drivers that lost the connection
    a.session = started_ ? rejoin_.session() : 0;
    const LobbySlotKind free = resumed_ ? LobbySlotKind::Waiting : LobbySlotKind::Open;
    if (started_) a.freeDrivers = uint8_t(std::clamp(lost_, 0, kPlayerSlots));
    else
        for (const LobbySlot& s : slots_) a.freeDrivers = uint8_t(a.freeDrivers + (s.kind == free));
    a.name = names_[0].empty() ? mine_.name : names_[0];
    a.version = programVersion_.substr(0, kMaxVersionBytes);
    return a;
}

void LobbyHost::update(uint32_t nowMs) {
    if (discovery_ && !started_) discovery_->update(discoveryAnswer(), nowMs); // recomp: LAN discovery
    for (auto it = closing_.begin(); it != closing_.end();) {
        if (int32_t(nowMs - it->second) >= 0) {
            net_->disconnect(it->first);
            it = closing_.erase(it);
        } else {
            ++it;
        }
    }
    std::vector<NetEvent> events;
    net_->poll(events);
    for (NetEvent& e : events) {
        switch (e.kind) {
        case NetEvent::Kind::Connected:
            if (started_) { net_->disconnect(e.peer); break; } // no joining a running game (B3)
            peers_.push_back(Peer{e.peer, Peer::State::AwaitingHello, {}, nowMs});
            break;
        case NetEvent::Kind::Disconnected:
        case NetEvent::Kind::Error: {
            Peer* p = find(e.peer);
            if (!p) break;
            const bool joined = p->state == Peer::State::Joined;
            const std::string who = p->name.empty() ? "#" + std::to_string(e.peer) : p->name;
            peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& q) { return q.peer == e.peer; }),
                         peers_.end());
            bool freed = false;
            for (int s = 0; s < kPlayerSlots; ++s)
                if (slots_[size_t(s)].kind == LobbySlotKind::Remote && slots_[size_t(s)].peer == e.peer) {
                    slots_[size_t(s)] = LobbySlot{origin_[size_t(s)], 0, nameOf(s, origin_[size_t(s)])}; // as before him
                    freed = true;
                }
            if (joined || freed) {
                note(who + " hat die Verbindung getrennt (" + e.reason + ").",
                     who + " has disconnected (" + e.reason + ").");
                event(LobbyEvent::Kind::Left, e.peer);
                broadcast();
            }
            break;
        }
        case NetEvent::Kind::Message: {
            Peer* p = find(e.peer);
            if (!p) break;
            Message m;
            std::string error;
            if (!ProtocolCodec::decode(e.body, board_, towns_, m, error)) {
                net_->disconnect(e.peer);
                break;
            }
            if (const auto* seat = std::get_if<SeatRequestMessage>(&m)) { // recomp: his own driver
                requestSeat(e.peer, seat->slot); // refused silently: the next Lobby shows the truth
                break;
            }
            const auto* hello = std::get_if<HelloMessage>(&m);
            if (!hello || p->state != Peer::State::AwaitingHello) break; // the lobby takes nothing else
            p->name = hello->name;
            int joined = 0;
            for (const Peer& q : peers_) joined += q.state == Peer::State::Joined;
            std::string why = ProtocolCodec::mismatch(mine_, *hello);
            if (why.empty() && joined >= kMaxJoined) why = english_ ? "the game is full" : "das Spiel ist voll";
            if (!why.empty()) {
                send(e.peer, JoinResultMessage{false, e.peer, why});
                closing_.emplace_back(e.peer, nowMs + kRefusalLingerMs);
                note("Ein Beitritt wurde abgelehnt: " + why + ".", "A join was refused: " + why + ".");
                event(LobbyEvent::Kind::Refused, e.peer);
                break; // removed from the candidates below
            }
            p->state = Peer::State::AwaitingApproval;
            const std::string who = p->name.empty() ? "#" + std::to_string(e.peer) : p->name;
            note(who + " möchte beitreten.", who + " wants to join.");
            break;
        }
        }
    }
    // A connection without its Hello in time ends (a peer that only keeps alive).
    for (const Peer& p : peers_)
        if (p.state == Peer::State::AwaitingHello && nowMs - p.since > helloMs_) closing_.emplace_back(p.peer, nowMs);
    // A refused peer is no candidate for confirmation.
    for (const auto& c : closing_)
        peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& q) { return q.peer == c.first; }),
                     peers_.end());
}

bool LobbyHost::approve(int peer, bool accept, uint32_t nowMs) {
    Peer* p = find(peer);
    if (!p || p->state != Peer::State::AwaitingApproval) return false;
    if (!accept) {
        send(peer, JoinResultMessage{false, peer, english_ ? "The host refused." : "Der Gastgeber hat abgelehnt."});
        closing_.emplace_back(peer, nowMs + kRefusalLingerMs);
        peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& q) { return q.peer == peer; }),
                     peers_.end());
        return true;
    }
    p->state = Peer::State::Joined;
    send(peer, JoinResultMessage{true, peer, {}});
    broadcast();
    return true;
}

bool LobbyHost::setSlot(int slot, LobbySlotKind kind, int peer) {
    if (slot < 0 || slot >= kPlayerSlots || started_) return false;
    if (kind == LobbySlotKind::Remote) {
        const Peer* p = find(peer);
        if (!p || p->state != Peer::State::Joined) return false;
        for (int i = 0; i < kPlayerSlots; ++i) // a peer plays one slot; his earlier one is as before him
            if (slots_[size_t(i)].kind == LobbySlotKind::Remote && slots_[size_t(i)].peer == peer && i != slot)
                slots_[size_t(i)] = LobbySlot{origin_[size_t(i)], 0, nameOf(i, origin_[size_t(i)])};
        if (slots_[size_t(slot)].kind != LobbySlotKind::Remote) origin_[size_t(slot)] = slots_[size_t(slot)].kind;
    }
    LobbySlot& s = slots_[size_t(slot)];
    s.kind = kind;
    s.peer = kind == LobbySlotKind::Remote ? peer : 0;
    const Peer* p = kind == LobbySlotKind::Remote ? find(peer) : nullptr;
    s.name = p && !p->name.empty() ? p->name : names_[size_t(slot)];
    broadcast();
    return true;
}

std::string LobbyHost::nameOf(int slot, LobbySlotKind kind) const {
    return kind == LobbySlotKind::Waiting ? seats_[size_t(slot)] : names_[size_t(slot)];
}

bool LobbyHost::namesMatch(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    const auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? char(c + 0x20) : char(c); };
    for (size_t i = 0; i < a.size(); ++i)
        if (fold(static_cast<unsigned char>(a[i])) != fold(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

int LobbyHost::waitingSlotFor(const std::string& name) const {
    for (int s = 0; s < kPlayerSlots; ++s)
        if (slots_[size_t(s)].kind == LobbySlotKind::Waiting && namesMatch(seats_[size_t(s)], name)) return s;
    return -1;
}

void LobbyHost::resume(const std::array<uint8_t, kPlayerSlots>& status, const std::array<std::string, kPlayerSlots>& seats) {
    if (started_) return;
    resumed_ = true;
    seats_ = seats;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const uint8_t v = status[size_t(s)];
        if (v != 0 && !seats[size_t(s)].empty()) {
            slots_[size_t(s)] = LobbySlot{LobbySlotKind::Waiting, 0, seats[size_t(s)]};
            origin_[size_t(s)] = LobbySlotKind::Waiting;
            continue;
        }
        seats_[size_t(s)].clear();
        const LobbySlotKind k = v == 1 ? LobbySlotKind::HostHuman : v == 2 ? LobbySlotKind::Computer : LobbySlotKind::Open;
        slots_[size_t(s)] = LobbySlot{k, 0, names_[size_t(s)]};
    }
    broadcast();
}

bool LobbyHost::requestSeat(int peer, int slot) {
    const Peer* p = find(peer);
    if (!p || p->state != Peer::State::Joined || started_ || slot < 0 || slot >= kPlayerSlots) return false;
    if (resumed_) // a reopened game: only the waiting slot saved for him (his name)
        return slots_[size_t(slot)].kind == LobbySlotKind::Waiting && namesMatch(seats_[size_t(slot)], p->name)
               && setSlot(slot, LobbySlotKind::Remote, peer);
    const LobbySlotKind k = slots_[size_t(slot)].kind;
    if (k != LobbySlotKind::Open && k != LobbySlotKind::Computer) return false; // not a human's, not another's
    return setSlot(slot, LobbySlotKind::Remote, peer);
}

bool LobbyHost::removePeer(int peer, const std::string& reason, uint32_t nowMs) {
    const Peer* p = find(peer);
    if (!p || started_) return false;
    send(peer, JoinResultMessage{false, peer, reason.substr(0, kMaxReasonBytes)});
    closing_.emplace_back(peer, nowMs + kRefusalLingerMs);
    peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& q) { return q.peer == peer; }),
                 peers_.end());
    for (int s = 0; s < kPlayerSlots; ++s) // his driver is off (user decision 2026-12-02); a
        if (slots_[size_t(s)].kind == LobbySlotKind::Remote && slots_[size_t(s)].peer == peer) { // reopened
            const LobbySlotKind k = resumed_ ? origin_[size_t(s)] : LobbySlotKind::Open;      // game's waits
            slots_[size_t(s)] = LobbySlot{k, 0, nameOf(s, k)};
        }
    broadcast();
    return true;
}

bool LobbyHost::canStart() const {
    int players = 0, humans = 0;
    for (const LobbySlot& s : slots_) {
        if (s.kind == LobbySlotKind::Waiting) return false; // a reopened game: every saved player placed
        players += s.kind != LobbySlotKind::Open;
        humans += s.kind == LobbySlotKind::HostHuman || s.kind == LobbySlotKind::Remote;
    }
    for (const Peer& p : peers_) {
        if (p.state != Peer::State::Joined) continue;
        bool seated = false;
        for (const LobbySlot& s : slots_) seated = seated || (s.kind == LobbySlotKind::Remote && s.peer == p.peer);
        if (!seated) return false;
    }
    return players >= 2 && humans >= 1;
}

std::array<uint8_t, kPlayerSlots> LobbyHost::statuses() const {
    std::array<uint8_t, kPlayerSlots> out{};
    for (int s = 0; s < kPlayerSlots; ++s) {
        const LobbySlotKind k = slots_[size_t(s)].kind;
        out[size_t(s)] = k == LobbySlotKind::Open ? 0 : k == LobbySlotKind::Computer ? 2 : 1;
    }
    return out;
}

bool LobbyHost::start() {
    if (!canStart() || started_) return false;
    started_ = true; // a started game is found again only while a driver waits for its player
    for (const Peer& p : peers_) // whoever is not in the game hears why
        if (p.state != Peer::State::Joined)
            send(p.peer, JoinResultMessage{false, p.peer, english_ ? "The game has begun." : "Das Spiel hat begonnen."});
    // Protocol 32: each network player's credential for his driver, before the Lobby that
    // starts his game (his LobbyClient reads both in order).
    for (int s = 0; s < kPlayerSlots; ++s)
        if (slots_[size_t(s)].kind == LobbySlotKind::Remote)
            if (const auto c = rejoin_.issue(s)) send(slots_[size_t(s)].peer, CredentialMessage{c->session, c->slot, c->token});
    broadcast();
    return true;
}

void LobbyHost::updateRunning(uint32_t nowMs, int lost) {
    lost_ = lost;
    if (discovery_ && started_) discovery_->update(discoveryAnswer(), nowMs, lost > 0); // read, answer only then
}

void LobbyHost::setHostName(const std::string& name) {
    if (name.empty() || started_) return;
    names_[0] = name;
    if (slots_[0].kind == LobbySlotKind::HostHuman) slots_[0].name = name;
    broadcast();
}

void LobbyHost::setDriverName(int slot, const std::string& name) {
    if (slot < 0 || slot >= kPlayerSlots || started_ || names_[size_t(slot)] == name) return;
    names_[size_t(slot)] = name;
    if (slots_[size_t(slot)].kind != LobbySlotKind::Remote) slots_[size_t(slot)].name = name;
    broadcast();
}

void LobbyHost::broadcast() {
    for (const Peer& p : peers_) {
        if (p.state != Peer::State::Joined) continue;
        LobbyMessage m;
        m.you = p.peer;
        m.slots = slots_;
        m.started = started_;
        m.resumed = resumed_;
        send(p.peer, m);
    }
}

bool LobbyClient::requestSeat(int slot) {
    if (state_ != State::Joined || slot < 0 || slot >= kPlayerSlots) return false;
    return net_->send(0, ProtocolCodec::encode(SeatRequestMessage{slot}));
}

std::unique_ptr<LobbyClient> LobbyClient::join(const std::string& address, uint16_t port, const HelloMessage& mine,
                                               const Board& board, const std::vector<Town>& towns, std::string& error,
                                               const NetOptions& options) {
    auto net = NetTransport::connect(address, port, options, error);
    if (!net) return nullptr;
    std::unique_ptr<LobbyClient> client(new LobbyClient(std::move(net), mine, board, towns));
    client->address_ = address;
    client->port_ = port;
    return client;
}

LobbyClient::LobbyClient(std::unique_ptr<NetTransport> net, const HelloMessage& mine, const Board& board,
                         const std::vector<Town>& towns)
    : net_(std::move(net)), mine_(mine), board_(board), towns_(towns) {}

// Protocol 32: a running game asks for the proof of a driver, once per connection. Only the
// stored credential of that session answers (HMAC over the host's nonce); a credential of
// another session at this address belongs to a game that is over there.
void LobbyClient::answerChallenge(const RejoinChallengeMessage& c) {
    if (proofSent_ || state_ != State::WaitingApproval) return;
    proofSent_ = true;
    RejoinProofMessage proof;
    if (key_ && key_->session == c.session) {
        proof.present = true;
        proof.slot = key_->slot;
        proof.proof = rejoinProof(key_->token, c.nonce, c.session, key_->slot);
    } else if (key_) {
        forgotten_ = key_->session;
    }
    net_->send(0, ProtocolCodec::encode(proof));
}

void LobbyClient::update() {
    std::vector<NetEvent> events;
    net_->poll(events);
    for (NetEvent& e : events) {
        if (state_ == State::Refused || state_ == State::Lost) break;
        switch (e.kind) {
        case NetEvent::Kind::Connected:
            net_->send(0, ProtocolCodec::encode(mine_));
            state_ = State::WaitingApproval;
            everConnected_ = true;
            break;
        case NetEvent::Kind::Disconnected:
        case NetEvent::Kind::Error:
            state_ = State::Lost;
            reason_ = e.reason;
            break;
        case NetEvent::Kind::Message: {
            Message m;
            std::string error;
            if (!ProtocolCodec::decode(e.body, board_, towns_, m, error)) {
                state_ = State::Lost;
                reason_ = error;
                net_->disconnect(0);
                break;
            }
            if (const auto* r = std::get_if<JoinResultMessage>(&m)) {
                if (r->accepted) {
                    state_ = State::Joined;
                    wasJoined_ = true;
                    peer_ = r->peer;
                } else {
                    state_ = State::Refused;
                    reason_ = r->reason;
                    net_->disconnect(0);
                    const RejoinRefusal f = r->refusal; // protocol 32: refused for good
                    if (key_ && proofSent_
                        && (f == RejoinRefusal::WrongToken || f == RejoinRefusal::GivenToComputer
                            || f == RejoinRefusal::GivenToHost))
                        forgotten_ = key_->session;
                }
            } else if (const auto* c = std::get_if<CredentialMessage>(&m)) {
                // Protocol 32: once per connection, from the host that accepted him, before
                // the Lobby that starts the game; a rejoining connection gets none.
                if (!credentialSeen_ && !key_ && state_ == State::Joined && !lobby_.started)
                    credential_ = RejoinCredential{c->session, c->slot, c->token};
                credentialSeen_ = true;
            } else if (const auto* c = std::get_if<RejoinChallengeMessage>(&m)) {
                answerChallenge(*c);
            } else if (const auto* l = std::get_if<LobbyMessage>(&m)) {
                lobby_ = *l;
                peer_ = l->you;
                if (l->started) state_ = State::Started;
            }
            break;
        }
        }
    }
}

} // namespace dtvr
