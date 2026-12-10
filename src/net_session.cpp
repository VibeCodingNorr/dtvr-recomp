// SPDX-License-Identifier: GPL-3.0-only
#include "net_session.hpp"

#include <algorithm>

namespace dtvr {

NetHostSession::NetHostSession(NetTransport& net, Authority& authority, HostClock& clock, Game& game,
                               const Board& board, const std::vector<Town>& towns,
                               std::vector<std::pair<int, int>> seats)
    : net_(net), authority_(authority), clock_(clock), game_(game), board_(board), towns_(towns),
      seats_(std::move(seats)) {
    game_.setNoticeTap([this](const Notice& n) { collected_.push_back(n); });
    game_.setCueTaps([this](const SoundCue& s) { cues_.sounds.push_back(s); },
                     [this](const FilmCue& f) { cues_.films.push_back(f); },
                     [this](const std::string& m) { cues_.music.push_back(m); });
}

NetHostSession::~NetHostSession() {
    game_.setNoticeTap({});
    game_.setCueTaps({}, {}, {});
}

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
    closeCandidates(); // protocol 32: refused or silent connections of the running game
    std::vector<NetEvent> events;
    net_.poll(events);
    for (NetEvent& e : events) {
        const int slot = slotOf(e.peer);
        if (slot < 0) { // not a player of this game: a rejoin's candidate (net_session_rejoin.cpp)
            candidateEvent(e);
            continue;
        }
        if (e.kind == NetEvent::Kind::Disconnected || e.kind == NetEvent::Kind::Error) {
            const SlotControl& c = authority_.control(slot);
            peerInput_.erase(e.peer); // nothing of his waits any more
            rejoinedPeers_.erase(e.peer);
            if (c.controller == Controller::RemoteHuman && c.client == e.peer && !lost_.count(slot)) {
                lost_.insert(slot);
                if (rejoin_) rejoin_->lost(slot); // his credential takes the driver back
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
        } else if (auto* rq = std::get_if<SnapshotRequestMessage>(&m)) {
            if (rq->resync) { // protocol 31: his mirror differed; only his state and mirror again
                resync_.insert(e.peer);
            } else {
                published_ = ~0ull; // sent again below
                sentShow_.reset();
                if (rejoinedPeers_.erase(e.peer)) { // protocol 32: a rejoined window runs now
                    for (const PendingStep& p : clock_.pending()) // its waiting steps are told again
                        if (p.client == e.peer && !p.done) announced_.erase(p.id);
                    if (rejoinHook_) rejoinHook_(slot, e.peer);
                }
            }
        } else if (auto* in = std::get_if<InputMessage>(&m)) {
            // Round mp-net-parity8: after a press of his whose InputDone has not come, it
            // waits (kMaxHeldInputs); taken, it is checked (takeInput).
            PeerInput& pi = peerInput_[e.peer];
            if (pi.holding() || !pi.held.empty()) {
                if (pi.held.size() < kMaxHeldInputs) pi.held.push_back(*in);
            } else {
                takeInput(e.peer, slot, *in);
            }
        } else if (auto* v = std::get_if<ViewPassMessage>(&m)) {
            const SlotControl& c = authority_.control(slot);
            if (Authority::actingSlot(game_) == slot && c.controller == Controller::RemoteHuman && c.client == e.peer) {
                if (viewPassHook_) viewPassHook_(*v);
                relay(e.peer, *v);
            }
        } else if (auto* d = std::get_if<InputDoneMessage>(&m)) {
            const SlotControl& c = authority_.control(slot);
            if (d->slot == slot && c.controller == Controller::RemoteHuman && c.client == e.peer) {
                if (doneHook_) doneHook_(slot, authority_.revision());
                relay(-1, InputDoneMessage{slot, authority_.revision()}); // the owner too (protocol 27)
                PeerInput& pi = peerInput_[e.peer];
                if (!pi.outstanding.empty()) pi.outstanding.pop_front();
                takeHeldInputs(e.peer, slot);
            }
        } else if (auto* sl = std::get_if<SlotShowMessage>(&m)) {
            // Only the player of the spin: the acting slot is this peer's network seat.
            const int acting = Authority::actingSlot(game_);
            if (slotHook_ && acting == slot && authority_.control(slot).controller == Controller::RemoteHuman
                && authority_.control(slot).client == e.peer && sl->slot.spin == game_.spinSerial())
                slotHook_(sl->slot);
        }
    }
    announcePending();
    publish();
}

bool NetHostSession::PeerInput::holding() const {
    return std::find(outstanding.begin(), outstanding.end(), true) != outstanding.end();
}

size_t NetHostSession::heldInputs() const {
    size_t n = 0;
    for (const auto& [peer, pi] : peerInput_) n += pi.held.size() + 1000 * size_t(pi.holding());
    return n;
}

size_t NetHostSession::heldInputs(int peer) const {
    const auto it = peerInput_.find(peer);
    return it == peerInput_.end() ? 0 : it->second.held.size();
}

// Only his own seat's input, and only while his player is the one whose input the host's
// window takes (seg1:00D2: everyone else's is dropped), checked when it is taken.
void NetHostSession::takeInput(int peer, int slot, InputMessage in) {
    const SlotControl& c = authority_.control(slot);
    const bool owner = !inputOwner_ || inputOwner_() == slot;
    // The presentation point never lies ahead of the host's state (a later revision would
    // hold every other client's stream for good).
    in.revision = std::min(in.revision, authority_.revision());
    if (in.slot != slot || !owner || c.controller != Controller::RemoteHuman || c.client != peer) return;
    if (in.kind == InputKind::SaveLabels) return; // protocol 28: only the host saves (its save dialog's labels)
    in.fromHost = false;
    if (inputHook_) inputHook_(in);
    publish(true); // the state of its point first
    relay(-1, in); // also back to him: his window handles it in this frame (protocol 12)
    const bool press = in.kind == InputKind::KeyDown || in.kind == InputKind::ButtonDown
                       || in.kind == InputKind::ButtonUp || in.kind == InputKind::Options
                       || in.kind == InputKind::PostedClose || in.kind == InputKind::ShowSkip;
    peerInput_[peer].outstanding.push_back(press); // his window answers each with InputDone
}

void NetHostSession::takeHeldInputs(int peer, int slot) {
    PeerInput& pi = peerInput_[peer];
    while (!pi.held.empty() && !pi.holding()) {
        const InputMessage in = pi.held.front();
        pi.held.pop_front();
        takeInput(peer, slot, in);
    }
}

void NetHostSession::relay(int except, const Message& m) {
    const std::vector<uint8_t> frame = ProtocolCodec::encode(m);
    for (const auto& [peer, seat] : seats_) // a rejoined window gets the stream once it runs (protocol 32)
        if (peer != except && !lost_.count(seat) && !rejoinedPeers_.count(peer)) net_.send(peer, frame);
}

void NetHostSession::beginFrame(uint32_t hostMs, uint32_t presentationMs, uint32_t sceneMs) {
    tick_ = TickMessage{hostMs, presentationMs, sceneMs, false};
    relay(-1, tick_);
    for (const auto& [peer, digest] : digests_) send(peer, digest);
    digests_.clear();
}

void NetHostSession::beginEvents() {
    TickMessage t = tick_;
    t.events = true;
    relay(-1, t);
    publish(true); // what the frame logic made: a client takes it after its own frame logic
}

void NetHostSession::announcePending() {
    for (const PendingStep& p : clock_.pending())
        if (p.client != kHostClient && !announced_.count(p.id)) {
            announced_.insert(p.id);
            send(p.client, PendingMessage{p.id, p.step.kind, p.revision});
        }
}

void NetHostSession::publish(bool force) {
    const bool cues = !cues_.sounds.empty() || !cues_.films.empty() || !cues_.music.empty();
    const bool showChanged = !sentShow_ || *sentShow_ != show_;
    if (published_ == authority_.revision() && collected_.empty() && !cues && !showChanged && resync_.empty()) return;
    const auto clock = std::chrono::steady_clock::now();
    if (!force && clock - lastPublish_ < std::chrono::milliseconds(interval_)) return; // bundled with the next
    lastPublish_ = clock;
    const bool changed = published_ != authority_.revision();
    published_ = authority_.revision();
    const int acting = Authority::actingSlot(game_);
    for (const auto& [peer, slot] : seats_) {
        if (lost_.count(slot) || rejoinedPeers_.count(peer)) continue;
        // State and mirror only when the game changed (messages alone change none) or the
        // peer's mirror differed (protocol 31).
        const bool resync = resync_.count(peer) > 0;
        if (changed || resync) {
            PublicSnapshotMessage s;
            s.revision = authority_.revision();
            s.state.emplace(game_, slot);
            send(peer, s);
            MirrorMessage mirror{authority_.revision(), SnapshotCodec::encodeFor(game_, slot, shuffle_++)};
            digests_[peer] = DigestMessage{mirror.revision, mirrorDigest(mirror.text)};
            send(peer, mirror);
            resyncsSent_ += resync;
        }
        std::vector<Notice> mine = noticesFor(collected_, slot, acting);
        while (!mine.empty()) { // in frames of at most kMaxNotices
            const size_t n = std::min(mine.size(), kMaxNotices);
            send(peer, NoticesMessage{std::vector<Notice>(mine.begin(), mine.begin() + long(n))});
            mine.erase(mine.begin(), mine.begin() + long(n));
        }
        if (cues) { // in parts of at most kMaxCues each
            CuesMessage part;
            for (size_t i = 0; i < cues_.sounds.size(); i += kMaxCues) {
                part.sounds.assign(cues_.sounds.begin() + long(i), cues_.sounds.begin() + long(std::min(cues_.sounds.size(), i + kMaxCues)));
                send(peer, part);
            }
            part.sounds.clear();
            part.films.assign(cues_.films.begin(), cues_.films.begin() + long(std::min(cues_.films.size(), kMaxCues)));
            part.music.assign(cues_.music.begin(), cues_.music.begin() + long(std::min(cues_.music.size(), kMaxCues)));
            if (!part.films.empty() || !part.music.empty()) send(peer, part);
        }
        if (showChanged) send(peer, ShowMessage{show_}); // after the state it refers to
    }
    sentShow_ = show_;
    resync_.clear();
    collected_.clear();
    cues_ = CuesMessage{};
}

bool NetHostSession::giveToComputer(int slot) {
    if (!lost_.count(slot)) return false;
    // A computer takes a turn over only at its start (seg2:5E93 works from ONFIELD alone):
    // inside the lost player's own move the host plays it on (giveToHost).
    if (slot == game_.currentPlayer() && (game_.phase() != Game::Phase::Roll || game_.spinPending())) return false;
    const int client = authority_.control(slot).client;
    if (!authority_.assignComputer(slot)) return false;
    lost_.erase(slot);
    if (rejoin_) rejoin_->handedOver(slot, true); // no network player's driver any more
    clock_.release(client); // his steps no longer wait (recomp)
    return true;
}

bool NetHostSession::giveToHost(int slot) {
    const int client = authority_.control(slot).client;
    if (!lost_.count(slot) || !authority_.assignLocal(slot)) return false;
    lost_.erase(slot);
    if (rejoin_) rejoin_->handedOver(slot, false);
    clock_.release(client); // his steps no longer wait: the host's window answers them (recomp)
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
        if (const auto* t = std::get_if<TickMessage>(&m)) noteTick(*t);
        if (std::holds_alternative<SessionEndMessage>(m)) { // protocol 32: at once, no frame follows it
            sessionEnded_ = true;
            continue;
        }
        inbox_.push_back(std::move(m));
    }
    frameTaken_ = false;
    catchUp();
    drain(Part::Frame);
}

void NetClientSession::release() {
    held_ = false;
    drain(frameTaken_ ? Part::Events : Part::Frame);
}

void NetClientSession::drainEvents() { drain(Part::Events); }

// The host clock now is this clock plus the largest difference seen at a tick's arrival in the
// last 512 ticks (a tick never arrives before it was sent: the largest is the least delayed).
void NetClientSession::noteTick(const TickMessage& t) {
    if (!clock_) return;
    offsets_.push_back(int32_t(t.hostMs - clock_()));
    if (offsets_.size() > 512) offsets_.pop_front();
    hostOffset_ = uint32_t(*std::max_element(offsets_.begin(), offsets_.end()));
}

bool NetClientSession::due(const TickMessage& t) const {
    if (!clock_ || !hostOffset_) return true;
    return int32_t(clock_() + *hostOffset_ - t.hostMs) >= int32_t(kPresentationDelayMs);
}

namespace {
bool frameTick(const Message& m) {
    const auto* t = std::get_if<TickMessage>(&m);
    return t && !t->events;
}
} // namespace

// Behind: while the host frame after the next one is due as well, the next one is taken whole.
void NetClientSession::catchUp() {
    while (!held_ && !lost_) {
        size_t first = 0;
        while (first < inbox_.size() && !frameTick(inbox_[first])) ++first;
        size_t next = first + 1;
        while (next < inbox_.size() && !frameTick(inbox_[next])) ++next;
        if (next >= inbox_.size() || !due(std::get<TickMessage>(inbox_[next]))) return;
        for (size_t i = 0; i < next && !held_ && !lost_; ++i) {
            Message m = std::move(inbox_.front());
            inbox_.pop_front();
            if (const auto* t = std::get_if<TickMessage>(&m)) {
                if (!t->events) frame_ = *t;
                noteDrive(*t);
            } else {
                handle(m);
            }
        }
    }
}

void NetClientSession::drain(Part part) {
    while (!held_ && !inbox_.empty() && !lost_) {
        if (const auto* t = std::get_if<TickMessage>(&inbox_.front())) {
            if (!t->events) { // a host frame: one per update, when due
                if (part == Part::Events || frameTaken_ || !due(*t)) return;
                frame_ = *t;
                frameTaken_ = true;
            } else if (part == Part::Frame && frameTaken_) {
                return; // its input part comes with drainEvents
            }
            noteDrive(*t);
            inbox_.pop_front();
            continue;
        }
        Message m = std::move(inbox_.front());
        inbox_.pop_front();
        handle(m);
    }
}

// A host frame's first part reaches the host's drive of that frame, which counts its passes
// from the frame before; its input part (after the drive) the next frame's drive, from this one.
void NetClientSession::noteDrive(const TickMessage& t) {
    if (t.events) {
        driveSince_ = t.presentationMs;
    } else {
        driveSince_ = lastFramePresentation_;
        lastFramePresentation_ = t.presentationMs;
    }
}

void NetClientSession::handle(Message& m) {
    {
        if (auto* s = std::get_if<PublicSnapshotMessage>(&m)) {
            revision_ = s->revision;
            state_.reset();
            state_.emplace(std::move(*s->state));
        } else if (auto* mm = std::get_if<MirrorMessage>(&m)) {
            std::string why;
            if (mirror_ && !SnapshotCodec::applyMirror(*mirror_, mm->text, why)) {
                lost_ = true; // a mirror the client cannot take: the host is not to be followed
                reason_ = why;
                net_.disconnect(0);
            } else {
                mirrorRevision_ = mm->revision;
                mirrored_ = true;
                check_.mirrorTaken();
                if (mirror_) { // round mp-net-parity9: when the host's drive saw these fields
                    FieldMark mark;
                    mark.since = driveSince_;
                    for (int p = 0; p < 8; ++p)
                        mark.fields[size_t(p)] = mirror_->players()[size_t(p)].status ? mirror_->playerField(p) : -1;
                    fieldMarks_.push_back(mark);
                    if (fieldMarks_.size() > kMaxFieldMarks) fieldMarks_.erase(fieldMarks_.begin());
                }
            }
        } else if (auto* n = std::get_if<NoticesMessage>(&m)) {
            for (Notice& x : n->notices) {
                if (mirror_) SnapshotCodec::injectNotice(*mirror_, std::move(x));
                else notices_.push_back(std::move(x));
            }
        } else if (auto* c = std::get_if<CuesMessage>(&m)) {
            if (mirror_) {
                for (const SoundCue& s : c->sounds) SnapshotCodec::injectSound(*mirror_, s);
                for (const FilmCue& f : c->films) SnapshotCodec::injectFilm(*mirror_, f);
                for (const std::string& x : c->music) SnapshotCodec::injectMusic(*mirror_, x);
            }
        } else if (const auto* d = std::get_if<DigestMessage>(&m)) {
            if (mirror_ && mirrored_ // protocol 31: the host's digest of the mirror it sent
                && check_.check(d->revision, d->digest, mirrorRevision_, [this] { return SnapshotCodec::hash(*mirror_); })
                       == MirrorCheck::Verdict::Resync)
                net_.send(0, ProtocolCodec::encode(SnapshotRequestMessage{revision_, true}));
        } else if (auto* sh = std::get_if<ShowMessage>(&m)) {
            show_ = sh->show;
            ++showCount_;
        } else if (auto* in = std::get_if<InputMessage>(&m)) {
            // The window holds the stream until its presentation reached the owner's point.
            if (in->slot == slot_) {
                if (ownHook_) ownHook_(*in); // its own, sent back (protocol 12)
            } else if (inputHook_ && !inputHook_(*in)) {
                held_ = true;
            }
        } else if (auto* v = std::get_if<ViewPassMessage>(&m)) {
            if (viewPassHook_) viewPassHook_(*v);
        } else if (const auto* rv = std::get_if<RejoinViewMessage>(&m)) {
            if (rejoinViewHook_) rejoinViewHook_(*rv); // protocol 32
        } else if (auto* cs = std::get_if<ComputerStepMessage>(&m)) {
            if (stepHook_ && !stepHook_(*cs)) held_ = true;
        } else if (auto* d = std::get_if<InputDoneMessage>(&m)) {
            if (doneHook_) doneHook_(d->slot, d->revision); // its own too (protocol 27)
        } else if (auto* a = std::get_if<AckMessage>(&m)) {
            results_[a->id] = a->result;
            if (results_.size() > 256) results_.erase(results_.begin());
        } else if (auto* p = std::get_if<PendingMessage>(&m)) {
            // The window may have reached the step already, at a state no older than the
            // one the host proposed it at: the answer goes out now (no waiting for a timeout).
            const auto reached = reached_.find(p->kind);
            if (reached != reached_.end() && reached->second >= p->revision) {
                reached_.erase(reached);
                presentationDone(p->pending);
            } else {
                pending_.push_back(*p);
            }
        }
    }
}

uint64_t NetClientSession::submit(CommandKind kind, int a, int b) { return submitClaiming(slot_, peer_, kind, a, b); }

uint64_t NetClientSession::submitClaiming(int slot, int client, CommandKind kind, int a, int b) {
    Command c;
    c.session = 1;
    c.id = nextId_++;
    // A held arrow and the Risiko keys count when they arrive (kAnyRevision); the others
    // expect the state this client has seen.
    const bool any = kind == CommandKind::Step || kind == CommandKind::RisikoPress || kind == CommandKind::RisikoStop;
    c.expectedRevision = any ? kAnyRevision : revision_;
    c.client = client;
    c.slot = slot; // its seat: the authority refuses it when another slot acts
    c.kind = kind;
    c.a = a;
    c.b = b;
    net_.send(0, ProtocolCodec::encode(CommandMessage{c}));
    lastSent_ = c.id;
    return c.id;
}

bool NetClientSession::awaitingHost() const {
    if (lastSent_ == 0) return false;
    const auto r = result(lastSent_);
    return !r || mirrorRevision_ < r->revision; // no answer yet, or its state not yet mirrored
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

void NetClientSession::requestSnapshot() {
    net_.send(0, ProtocolCodec::encode(SnapshotRequestMessage{revision_}));
}

void NetClientSession::proposed(ClockKind kind) {
    for (auto it = pending_.begin(); it != pending_.end(); ++it)
        if (it->kind == kind) {
            presentationDone(it->pending);
            pending_.erase(it);
            return;
        }
    reached_[kind] = std::max(revision_, mirrorRevision_); // answered when its Pending comes
}

void NetClientSession::sendSlotShow(const SlotShow& slot) {
    if (sentSlot_ && *sentSlot_ == slot) return;
    sentSlot_ = slot;
    net_.send(0, ProtocolCodec::encode(SlotShowMessage{slot}));
}

void NetClientSession::sendInput(const InputMessage& input) {
    net_.send(0, ProtocolCodec::encode(input));
}

void NetClientSession::sendViewPass(const ViewPassMessage& pass) {
    net_.send(0, ProtocolCodec::encode(pass));
}

void NetClientSession::sendInputDone() {
    net_.send(0, ProtocolCodec::encode(InputDoneMessage{slot_, 0}));
}

void NetClientSession::presentationDone(uint64_t pending) {
    net_.send(0, ProtocolCodec::encode(PresentationDoneMessage{PresentationDone{pending, peer_}}));
}

} // namespace dtvr
