// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (protocol 32; docs/architecture.md "Network game: rejoining after a lost
// connection"): the host session's admission of a lost network player to the running game.
// No rule of rally.exe is involved; the joiner proves his driver by answering a random
// challenge with the token the host gave him at the start (rejoin.hpp). Nothing here logs a
// token or a proof.
#include "net_session.hpp"

#include <algorithm>

namespace dtvr {

namespace {
constexpr uint32_t kRefusalLingerMs = 500; // the refusal goes out before the connection ends
} // namespace

void NetHostSession::closeCandidates() {
    const Clock::time_point now = Clock::now();
    for (auto it = closing_.begin(); it != closing_.end();) {
        if (now >= it->second) {
            net_.disconnect(it->first);
            it = closing_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = candidates_.begin(); it != candidates_.end();) { // no Hello in time
        if (now - it->since > std::chrono::milliseconds(kCandidateHelloMs)) {
            net_.disconnect(it->peer);
            it = candidates_.erase(it);
        } else {
            ++it;
        }
    }
}

void NetHostSession::refuseCandidate(int peer, const std::string& reason, RejoinRefusal refusal) {
    candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(), [&](const Candidate& c) { return c.peer == peer; }),
                      candidates_.end());
    send(peer, JoinResultMessage{false, peer, reason.substr(0, kMaxReasonBytes), refusal});
    closing_.emplace_back(peer, Clock::now() + std::chrono::milliseconds(kRefusalLingerMs));
}

void NetHostSession::candidateEvent(const NetEvent& e) {
    const auto known = std::find_if(candidates_.begin(), candidates_.end(), [&](const Candidate& c) { return c.peer == e.peer; });
    const bool closing = std::any_of(closing_.begin(), closing_.end(), [&](const auto& c) { return c.first == e.peer; });
    switch (e.kind) {
    case NetEvent::Kind::Connected:
        if (!rejoin_ || candidates_.size() >= kMaxCandidates) { // no rejoining, or too many at once
            net_.disconnect(e.peer);
            return;
        }
        candidates_.push_back(Candidate{e.peer, Clock::now()});
        return;
    case NetEvent::Kind::Disconnected:
    case NetEvent::Kind::Error:
        if (known != candidates_.end()) candidates_.erase(known);
        closing_.erase(std::remove_if(closing_.begin(), closing_.end(), [&](const auto& c) { return c.first == e.peer; }),
                       closing_.end());
        return;
    case NetEvent::Kind::Message: break;
    }
    if (known == candidates_.end() || closing) return; // an old seat's late message, or refused already
    Message m;
    std::string error;
    if (!ProtocolCodec::decode(e.body, board_, towns_, m, error)) {
        candidates_.erase(known);
        net_.disconnect(e.peer); // a malformed message ends the connection
        return;
    }
    if (const auto* hello = std::get_if<HelloMessage>(&m)) {
        if (known->challenged) { // one Hello per connection
            refuseRejoin(e.peer, RejoinRefusal::NoCredential);
            return;
        }
        if (const std::string why = ProtocolCodec::mismatch(mine_, *hello); !why.empty()) {
            refuseCandidate(e.peer, why);
            return;
        }
        known->challenged = true;
        known->nonce = randomRejoinNonce(); // fresh for this connection
        send(e.peer, RejoinChallengeMessage{rejoin_->session(), known->nonce});
        return;
    }
    const auto* proof = std::get_if<RejoinProofMessage>(&m);
    if (!proof) return; // nothing else before it is admitted (keepalives, a seat request)
    if (!known->challenged || !proof->present) {
        refuseRejoin(e.peer, RejoinRefusal::NoCredential);
        return;
    }
    const RejoinTable::Verdict v = rejoin_->prove(proof->slot, known->nonce, proof->proof);
    known->nonce = RejoinNonce{}; // used once
    if (!v.accepted() || !lost_.count(v.slot)) {
        refuseRejoin(e.peer, v.accepted() ? RejoinRefusal::StillConnected : v.refusal);
        return;
    }
    candidates_.erase(known);
    readmit(e.peer, v.slot);
}

void NetHostSession::refuseRejoin(int peer, RejoinRefusal why) {
    std::string text = rejoinRefusalText(why, english_);
    std::string note = rejoinRefusalText(why, english_);
    if (!note.empty() && note.back() == '.') note.pop_back(); // the note adds its own
    notes_.push_back(english_ ? "A join of the running game was refused: " + note + "."
                              : "Ein Beitritt zum laufenden Spiel wurde abgelehnt: " + note + ".");
    refuseCandidate(peer, text, why);
}

LobbyMessage NetHostSession::lobbyFor(int peer) const {
    LobbyMessage m;
    m.you = peer;
    for (int s = 0; s < kPlayerSlots; ++s) {
        const SlotControl& c = authority_.control(s);
        LobbySlot& slot = m.slots[size_t(s)];
        slot.kind = c.controller == Controller::RemoteHuman ? LobbySlotKind::Remote
                    : c.controller == Controller::Computer  ? LobbySlotKind::Computer
                    : c.controller == Controller::LocalHuman ? LobbySlotKind::HostHuman
                                                              : LobbySlotKind::Open;
        slot.peer = c.controller == Controller::RemoteHuman ? c.client : 0;
        if (c.controller != Controller::Open) slot.name = game_.playerName(s).substr(0, kMaxNameBytes);
        if (!validUtf8(slot.name)) slot.name.clear();
    }
    m.started = true;
    m.resumed = true; // the game goes on: no start announcement
    m.rejoined = true;
    return m;
}

// The lost driver goes to the new connection: the authority's owner, the seat, the steps
// waiting for his view; the game's pause ends with the last lost driver back.
void NetHostSession::readmit(int peer, int slot) {
    const int old = authority_.control(slot).client;
    if (!authority_.assignRemote(slot, peer)) {
        refuseRejoin(peer, RejoinRefusal::WrongToken);
        return;
    }
    for (auto& seat : seats_)
        if (seat.second == slot) seat.first = peer;
    clock_.retarget(old, peer); // told to him once his window runs (SnapshotRequest)
    peerInput_.erase(old);
    digests_.erase(old);
    resync_.erase(old);
    lost_.erase(slot);
    rejoin_->rejoined(slot);
    rejoinedPeers_.insert(peer);
    ++rejoins_;
    send(peer, JoinResultMessage{true, peer, {}});
    send(peer, lobbyFor(peer));
    const std::string who = game_.playerName(slot);
    notes_.push_back(english_ ? who + " is back." : who + " ist wieder da.");
}

void NetHostSession::sendNotices(int peer, std::vector<Notice> notices) {
    while (!notices.empty()) {
        const size_t n = std::min(notices.size(), kMaxNotices);
        send(peer, NoticesMessage{std::vector<Notice>(notices.begin(), notices.begin() + long(n))});
        notices.erase(notices.begin(), notices.begin() + long(n));
    }
}

} // namespace dtvr
