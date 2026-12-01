// SPDX-License-Identifier: GPL-3.0-only
#include "net_session.hpp"

namespace dtvr {

NetHostSession::NetHostSession(NetTransport& net, Authority& authority, HostClock& clock, Game& game,
                               const Board& board, const std::vector<Town>& towns,
                               std::vector<std::pair<int, int>> seats)
    : net_(net), authority_(authority), clock_(clock), game_(game), board_(board), towns_(towns),
      seats_(std::move(seats)) {
    game_.setNoticeTap([this](const Notice& n) { collected_.push_back(n); });
}

NetHostSession::~NetHostSession() { game_.setNoticeTap({}); }

int NetHostSession::slotOf(int peer) const {
    for (const auto& [p, slot] : seats_)
        if (p == peer) return slot;
    return -1;
}

std::vector<std::string> NetHostSession::takeNotes() {
    std::vector<std::string> out;
    out.swap(notes_);
    return out;
}

void NetHostSession::update() {
    std::vector<NetEvent> events;
    net_.poll(events);
    for (NetEvent& e : events) {
        const int slot = slotOf(e.peer);
        if (slot < 0) continue; // not a player of this game
        if (e.kind == NetEvent::Kind::Disconnected || e.kind == NetEvent::Kind::Error) {
            const SlotControl& c = authority_.control(slot);
            if (c.controller == Controller::RemoteHuman && c.client == e.peer && !lost_.count(slot)) {
                lost_.insert(slot);
                const std::string who = game_.playerName(slot);
                notes_.push_back(english_ ? who + " has lost the connection. The game waits."
                                          : who + " hat die Verbindung verloren. Das Spiel wartet.");
            }
            continue;
        }
        if (e.kind != NetEvent::Kind::Message) continue;
        Message m;
        std::string error;
        if (!ProtocolCodec::decode(e.body, board_, towns_, m, error)) {
            net_.disconnect(e.peer); // a malformed message ends the connection
            continue;
        }
        if (auto* c = std::get_if<CommandMessage>(&m)) {
            Command command = c->command;
            command.client = e.peer; // the connection decides who sends
            const CommandResult r = authority_.submit(command);
            send(e.peer, AckMessage{e.peer, command.id, r});
        } else if (auto* d = std::get_if<PresentationDoneMessage>(&m)) {
            clock_.presentationDone(PresentationDone{d->done.pending, e.peer});
        } else if (std::get_if<SnapshotRequestMessage>(&m)) {
            published_ = ~0ull; // sent again below
        }
    }
    announcePending();
    publish();
}

void NetHostSession::announcePending() {
    for (const PendingStep& p : clock_.pending())
        if (p.client != kHostClient && !announced_.count(p.id)) {
            announced_.insert(p.id);
            send(p.client, PendingMessage{p.id, p.step.kind});
        }
}

void NetHostSession::publish() {
    if (published_ == authority_.revision() && collected_.empty()) return;
    published_ = authority_.revision();
    const int acting = Authority::actingSlot(game_);
    for (const auto& [peer, slot] : seats_) {
        if (lost_.count(slot)) continue;
        PublicSnapshotMessage s;
        s.revision = authority_.revision();
        s.state.emplace(game_, slot);
        send(peer, s);
        std::vector<Notice> mine = noticesFor(collected_, slot, acting);
        while (!mine.empty()) { // in frames of at most kMaxNotices
            const size_t n = std::min(mine.size(), kMaxNotices);
            send(peer, NoticesMessage{std::vector<Notice>(mine.begin(), mine.begin() + long(n))});
            mine.erase(mine.begin(), mine.begin() + long(n));
        }
    }
    collected_.clear();
}

bool NetHostSession::giveToComputer(int slot) {
    if (!lost_.count(slot)) return false;
    // A computer takes a turn over only at its start (seg2:5E93 works from ONFIELD alone):
    // inside the lost player's own move the host plays it on (giveToHost).
    if (slot == game_.currentPlayer() && (game_.phase() != Game::Phase::Roll || game_.spinPending())) return false;
    if (!authority_.assignComputer(slot)) return false;
    lost_.erase(slot);
    return true;
}

bool NetHostSession::giveToHost(int slot) {
    if (!lost_.count(slot) || !authority_.assignLocal(slot)) return false;
    lost_.erase(slot);
    return true;
}

NetClientSession::NetClientSession(NetTransport& net, int peer, int slot, const Board& board,
                                   const std::vector<Town>& towns)
    : net_(net), peer_(peer), slot_(slot), board_(board), towns_(towns) {}

void NetClientSession::update() {
    std::vector<NetEvent> events;
    net_.poll(events);
    for (NetEvent& e : events) {
        if (e.kind == NetEvent::Kind::Disconnected || e.kind == NetEvent::Kind::Error) {
            lost_ = true;
            reason_ = e.reason;
            continue;
        }
        if (e.kind != NetEvent::Kind::Message) continue;
        Message m;
        std::string error;
        if (!ProtocolCodec::decode(e.body, board_, towns_, m, error)) {
            lost_ = true;
            reason_ = error;
            net_.disconnect(0);
            continue;
        }
        if (auto* s = std::get_if<PublicSnapshotMessage>(&m)) {
            revision_ = s->revision;
            state_.reset();
            state_.emplace(std::move(*s->state));
        } else if (auto* n = std::get_if<NoticesMessage>(&m)) {
            for (Notice& x : n->notices) notices_.push_back(std::move(x));
        } else if (auto* a = std::get_if<AckMessage>(&m)) {
            results_[a->id] = a->result;
            if (results_.size() > 256) results_.erase(results_.begin());
        } else if (auto* p = std::get_if<PendingMessage>(&m)) {
            pending_.push_back(*p);
        }
    }
}

uint64_t NetClientSession::submit(CommandKind kind, int a, int b) {
    Command c;
    c.session = 1;
    c.id = nextId_++;
    // A held arrow and the Risiko keys count when they arrive (kAnyRevision); the others
    // expect the state this client has seen.
    const bool any = kind == CommandKind::Step || kind == CommandKind::RisikoPress || kind == CommandKind::RisikoStop;
    c.expectedRevision = any ? kAnyRevision : revision_;
    c.client = peer_;
    c.slot = slot_; // its seat: the authority refuses it when another slot acts
    c.kind = kind;
    c.a = a;
    c.b = b;
    net_.send(0, ProtocolCodec::encode(CommandMessage{c}));
    return c.id;
}

std::optional<CommandResult> NetClientSession::result(uint64_t id) const {
    const auto it = results_.find(id);
    if (it == results_.end()) return std::nullopt;
    return it->second;
}

std::vector<Notice> NetClientSession::takeNotices() {
    std::vector<Notice> out;
    out.swap(notices_);
    return out;
}

std::vector<PendingMessage> NetClientSession::takePending() {
    std::vector<PendingMessage> out;
    out.swap(pending_);
    return out;
}

void NetClientSession::presentationDone(uint64_t pending) {
    net_.send(0, ProtocolCodec::encode(PresentationDoneMessage{PresentationDone{pending, peer_}}));
}

} // namespace dtvr
