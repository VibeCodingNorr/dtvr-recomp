// SPDX-License-Identifier: GPL-3.0-only
#include "protocol.hpp"

#include "edition.hpp"
#include "protocol_wire.hpp"
#include "save.hpp"
#include "settings.hpp"
#include "snapshot.hpp"

#include <stdexcept>
#include <type_traits>

namespace dtvr {

namespace {

constexpr int kMaxClient = 255;
constexpr int64_t kInt = 0x7fffffff;

// A point relative to a window names it and the sender's size of its rectangle.
bool inputPointValid(InputAnchor anchor, InputWindow window, uint16_t w, uint16_t h) {
    if (anchor != InputAnchor::Window && anchor != InputAnchor::Control && anchor != InputAnchor::Edge) return true;
    return window != InputWindow::None && w >= 1 && h >= 1;
}

void writeCommand(std::vector<uint8_t>& o, const Command& c) {
    wire::u32(o, c.session);
    wire::u64(o, c.id);
    wire::u64(o, c.expectedRevision);
    wire::i32(o, c.client);
    wire::i32(o, c.slot);
    wire::u8(o, uint8_t(c.kind));
    wire::i32(o, c.a);
    wire::i32(o, c.b);
}

bool readCommand(wire::Reader& r, Command& c) {
    uint8_t kind = 0;
    if (!r.u32(c.session) || !r.u64(c.id) || !r.u64(c.expectedRevision) || !r.i32(c.client, 0, kMaxClient)
        || !r.i32(c.slot, -1, kPlayerSlots - 1) || !r.u8(kind) || kind >= kCommandKinds || !r.i32(c.a, -kInt, kInt)
        || !r.i32(c.b, -kInt, kInt))
        return false;
    c.kind = CommandKind(kind);
    return true;
}

void writeStep(std::vector<uint8_t>& o, const ClockStep& s) {
    wire::u8(o, uint8_t(s.kind));
    wire::u8(o, uint8_t(s.call));
    wire::i32(o, s.a);
    wire::i32(o, s.b);
}

bool readStep(wire::Reader& r, ClockStep& s) {
    uint8_t kind = 0, call = 0;
    if (!r.u8(kind) || kind >= kClockKinds || !r.u8(call) || call >= kCommandKinds || !r.i32(s.a, -kInt, kInt)
        || !r.i32(s.b, -kInt, kInt))
        return false;
    s.kind = ClockKind(kind);
    s.call = CommandKind(call);
    return true;
}

void writeSlotShow(std::vector<uint8_t>& o, const SlotShow& s) {
    for (int32_t v : {s.spin, s.pass, s.stopPass}) wire::i32(o, v);
    for (bool b : {s.lever, s.released, s.cancelled}) wire::u8(o, b);
    wire::u32(o, s.leverAt);
    wire::u32(o, s.releasedAt);
}

bool readSlotShow(wire::Reader& r, SlotShow& s) {
    return r.i32(s.spin, 0, kInt) && r.i32(s.pass, 0, kInt) && r.i32(s.stopPass, -1, kInt) && r.flag(s.lever)
           && r.flag(s.released) && r.flag(s.cancelled) && r.u32(s.leverAt) && r.u32(s.releasedAt);
}

// Protocol 17: the host loop's answers of one device question (AnnounceCalls).
void writeCalls(std::vector<uint8_t>& o, const AnnounceCalls& c) {
    if (!c.valid()) throw std::length_error("protocol: announcement calls out of range");
    wire::i32(o, c.calls);
    wire::i32(o, c.base);
    wire::u8(o, c.baseValue);
    wire::u8(o, uint8_t(c.toggles.size()));
    for (int32_t t : c.toggles) wire::i32(o, t);
}

bool readCalls(wire::Reader& r, AnnounceCalls& c) {
    uint8_t n = 0;
    if (!r.i32(c.calls, 0, kInt) || !r.i32(c.base, 0, kInt) || !r.flag(c.baseValue) || !r.u8(n)
        || n > AnnounceCalls::kMaxToggles)
        return false;
    c.toggles.assign(n, 0);
    for (int32_t& t : c.toggles)
        if (!r.i32(t, 1, kInt)) return false;
    return c.valid();
}

} // namespace

std::vector<uint8_t> ProtocolCodec::encode(const Message& message) {
    std::vector<uint8_t> o(4, 0); // the length, written last
    wire::u8(o, uint8_t(message.index() + 1)); // MessageType follows the variant order
    if (const auto* m = std::get_if<HelloMessage>(&message)) {
        wire::u16(o, m->protocol);
        wire::u16(o, m->rules);
        wire::u16(o, m->saveFormat);
        o.insert(o.end(), m->exeSha256.begin(), m->exeSha256.end());
        wire::u64(o, m->dataFingerprint);
        wire::str(o, m->name, kMaxNameBytes);
    } else if (const auto* m = std::get_if<CommandMessage>(&message)) {
        writeCommand(o, m->command);
    } else if (const auto* m = std::get_if<AckMessage>(&message)) {
        wire::i32(o, m->client);
        wire::u64(o, m->id);
        wire::u8(o, m->result.accepted);
        wire::u8(o, uint8_t(m->result.reason));
        wire::u64(o, m->result.revision);
        wire::u8(o, m->result.ruleResult);
        wire::u8(o, m->result.duplicate);
    } else if (const auto* m = std::get_if<EventMessage>(&message)) {
        wire::u8(o, uint8_t(m->entry.type));
        wire::u64(o, m->entry.revision);
        wire::i32(o, m->result);
        switch (m->entry.type) {
        case LogEntry::Type::Command: writeCommand(o, m->entry.command); break;
        case LogEntry::Type::Clock: writeStep(o, m->entry.step); break;
        case LogEntry::Type::Rule:
            wire::u8(o, uint8_t(m->entry.rule));
            wire::i32(o, m->entry.value);
            break;
        }
    } else if (const auto* m = std::get_if<PresentationDoneMessage>(&message)) {
        wire::u64(o, m->done.pending);
        wire::i32(o, m->done.client);
    } else if (const auto* m = std::get_if<PublicSnapshotMessage>(&message)) {
        if (!m->state) throw std::length_error("protocol: snapshot without a state");
        wire::u64(o, m->revision);
        writeState(o, *m->state);
    } else if (const auto* m = std::get_if<NoticesMessage>(&message)) {
        if (m->notices.size() > kMaxNotices) throw std::length_error("protocol: too many notices");
        wire::u32(o, uint32_t(m->notices.size()));
        for (const Notice& n : m->notices) writeNotice(o, n);
    } else if (const auto* m = std::get_if<SnapshotRequestMessage>(&message)) {
        wire::u64(o, m->lastRevision);
        wire::u8(o, m->resync);
    } else if (const auto* m = std::get_if<DigestMessage>(&message)) {
        wire::u64(o, m->revision);
        wire::u64(o, m->digest);
    } else if (const auto* m = std::get_if<RejoinViewMessage>(&message)) {
        if (m->slot < 0 || m->slot >= kPlayerSlots || m->windows > kRejoinWindows)
            throw std::length_error("protocol: rejoin view");
        wire::u8(o, uint8_t(m->slot));
        wire::u8(o, m->windows);
    } else if (const auto* m = std::get_if<CredentialMessage>(&message)) {
        if (m->session == 0 || m->slot < 0 || m->slot >= kRejoinSlots) throw std::length_error("protocol: credential");
        wire::u64(o, m->session);
        wire::u8(o, uint8_t(m->slot));
        o.insert(o.end(), m->token.begin(), m->token.end());
    } else if (std::holds_alternative<SessionEndMessage>(message)) {
        // no payload
    } else if (const auto* m = std::get_if<RejoinChallengeMessage>(&message)) {
        if (m->session == 0) throw std::length_error("protocol: challenge without a session");
        wire::u64(o, m->session);
        o.insert(o.end(), m->nonce.begin(), m->nonce.end());
    } else if (const auto* m = std::get_if<RejoinProofMessage>(&message)) {
        if (m->present && (m->slot < 0 || m->slot >= kRejoinSlots)) throw std::length_error("protocol: proof slot");
        wire::u8(o, m->present);
        if (m->present) {
            wire::u8(o, uint8_t(m->slot));
            o.insert(o.end(), m->proof.begin(), m->proof.end());
        }
    } else if (const auto* m = std::get_if<JoinResultMessage>(&message)) {
        if (m->refusal > RejoinRefusal::GivenToHost) throw std::length_error("protocol: refusal");
        wire::u8(o, m->accepted);
        wire::i32(o, m->peer);
        wire::str(o, m->reason, kMaxReasonBytes);
        wire::u8(o, uint8_t(m->refusal));
    } else if (const auto* m = std::get_if<LobbyMessage>(&message)) {
        wire::i32(o, m->you);
        for (const LobbySlot& s : m->slots) {
            wire::u8(o, uint8_t(s.kind));
            wire::i32(o, s.peer);
            wire::str(o, s.name, kMaxNameBytes);
        }
        wire::u8(o, m->started);
        wire::u8(o, m->resumed);
        wire::u8(o, m->rejoined);
    } else if (const auto* m = std::get_if<PendingMessage>(&message)) {
        wire::u64(o, m->pending);
        wire::u8(o, uint8_t(m->kind));
        wire::u64(o, m->revision);
    } else if (const auto* m = std::get_if<MirrorMessage>(&message)) {
        wire::u64(o, m->revision);
        if (m->text.size() > kMaxFrameBytes - 64) throw std::length_error("protocol: mirror too large");
        wire::u32(o, uint32_t(m->text.size()));
        o.insert(o.end(), m->text.begin(), m->text.end());
    } else if (const auto* m = std::get_if<CuesMessage>(&message)) {
        if (m->sounds.size() > kMaxCues || m->films.size() > kMaxCues || m->music.size() > kMaxCues)
            throw std::length_error("protocol: too many cues");
        wire::u32(o, uint32_t(m->sounds.size()));
        for (const SoundCue& s : m->sounds)
            for (int v : {s.channel, s.sound, s.loops, s.afterNotice, s.pauseMs}) wire::i32(o, v);
        wire::u32(o, uint32_t(m->films.size()));
        for (const FilmCue& f : m->films) {
            wire::i32(o, f.film);
            wire::i32(o, f.loops);
        }
        wire::u32(o, uint32_t(m->music.size()));
        for (const std::string& s : m->music) wire::str(o, s, 8);
    } else if (const auto* m = std::get_if<ShowMessage>(&message)) {
        const ShowState& s = m->show;
        for (int32_t v : {s.announceSerial, s.finishSerial, s.balanceSerial}) wire::i32(o, v);
        for (bool b : {s.announceActive, s.finishActive, s.balanceActive}) wire::u8(o, b);
        writeSlotShow(o, s.slot);
        wire::i32(o, s.viewX);
        wire::i32(o, s.viewY);
        wire::u8(o, s.viewZoom);
        wire::u32(o, s.clockMs);
        wire::u32(o, s.computerOps);
        wire::u8(o, s.views);
        wire::u8(o, s.animations);
        wire::u32(o, s.announceSeed);
        wire::i32(o, s.ambientX);
        wire::i32(o, s.ambientY);
        wire::u32(o, s.ambientSince);
        const AnnounceProgress& a = s.announceProgress;
        wire::i32(o, a.passes);
        for (int32_t e : a.entered) wire::i32(o, e);
        wire::u32(o, a.keys);
        wire::i32(o, a.keyPass);
        writeCalls(o, a.talk);
        writeCalls(o, a.cue);
        const BalanceProgress& b = s.balanceProgress; // protocol 18
        if (b.passes < 0) throw std::length_error("protocol: balance passes out of range");
        wire::i32(o, b.passes);
        for (const AnnounceCalls* c : {&b.voice, &b.talk, &b.clicks, &b.escapes, &b.ends}) writeCalls(o, *c);
        // Protocol 19: the finish's passes, the victory's show.
        const VictoryProgress& v = s.victoryProgress;
        if (s.finishPasses < 0 || v.passes < 0) throw std::length_error("protocol: show passes out of range");
        wire::i32(o, s.finishPasses);
        wire::u8(o, s.victoryActive);
        wire::i32(o, v.passes);
        for (const AnnounceCalls* c : {&v.talk, &v.cue, &v.playing}) writeCalls(o, *c);
        for (const VehicleAnimState& a : s.vehicleAnims) {
            if (!a.valid()) throw std::length_error("protocol: vehicle animation out of range");
            wire::i32(o, a.key);
            wire::u32(o, a.start);
            wire::i32(o, a.base);
            wire::i32(o, a.countdown);
        }
        // Protocol 20: the card film, the subtitle text.
        if (s.filmSerial < 0 || s.filmFrames < 0 || s.filmFrames > kMaxFilmFrames)
            throw std::length_error("protocol: film out of range");
        wire::i32(o, s.filmSerial);
        wire::u8(o, s.filmActive);
        wire::i32(o, s.filmFrames);
        wire::u16(o, s.subtitle);
        // Protocol 21: the notices closed by the host's timeout, the water cycle.
        if (s.computerClosed.size() > ShowState::kMaxComputerClosed || s.cyclePhase < 0 || s.cyclePhase > 9)
            throw std::length_error("protocol: show out of range");
        wire::u8(o, uint8_t(s.computerClosed.size()));
        for (size_t i = 0; i < s.computerClosed.size(); ++i) {
            if (s.computerClosed[i] < 0 || (i > 0 && s.computerClosed[i] <= s.computerClosed[i - 1]))
                throw std::length_error("protocol: closed notices out of order");
            wire::i32(o, s.computerClosed[i]);
        }
        wire::u8(o, s.cycleHeld);
        wire::u8(o, uint8_t(s.cyclePhase));
        // Protocol 22: Dr. Drago's frames.
        const DragoAnimState& d = s.dragoAnim;
        if (!d.valid()) throw std::length_error("protocol: Dr. Drago's animation out of range");
        for (int32_t v : {d.mainRecord, d.mainFrame, d.mainCountdown, d.secondRecord, d.secondFrame, d.secondCountdown})
            wire::i32(o, v);
        wire::u32(o, d.pass);
        if (s.labelTurn < -1) throw std::length_error("protocol: label turn out of range");
        wire::i32(o, s.labelTurn);
        wire::u8(o, s.lostSlots); // protocol 24: any of the eight bits
        if (s.sceneNotice < -1) throw std::length_error("protocol: scene notice out of range");
        wire::i32(o, s.sceneNotice); // protocol 29
        wire::u32(o, s.sceneStart);
    } else if (const auto* m = std::get_if<SeatRequestMessage>(&message)) {
        if (m->slot < 0 || m->slot >= kPlayerSlots) throw std::length_error("protocol: seat out of range");
        wire::u8(o, uint8_t(m->slot));
    } else if (const auto* m = std::get_if<SlotShowMessage>(&message)) {
        writeSlotShow(o, m->slot);
    } else if (const auto* m = std::get_if<InputMessage>(&message)) {
        if (m->slot < 0 || m->slot >= kPlayerSlots) throw std::length_error("protocol: input slot out of range");
        wire::u8(o, uint8_t(m->slot));
        wire::u8(o, uint8_t(m->kind));
        wire::i32(o, m->key);
        wire::u16(o, m->mod);
        wire::u8(o, m->repeat);
        wire::u8(o, m->button);
        wire::u8(o, m->clicks);
        wire::i32(o, m->x);
        wire::i32(o, m->y);
        wire::u8(o, uint8_t(m->anchor));
        wire::u8(o, uint8_t(m->window));
        wire::u8(o, m->control);
        wire::u16(o, m->base);
        wire::u16(o, m->w);
        wire::u16(o, m->h);
        wire::u64(o, m->revision);
        wire::i32(o, m->field);
        wire::u8(o, m->moving);
        wire::i32(o, m->notice);
        wire::u16(o, m->options); // protocol 28
        wire::u8(o, m->fromHost);
        if (m->kind == InputKind::SaveLabels) {
            if (m->texts.size() != kSaveLabels) throw std::length_error("protocol: save labels");
            for (const std::string& t : m->texts) wire::str(o, t, kMaxSaveLabelBytes);
        } else if (!m->texts.empty()) {
            throw std::length_error("protocol: texts of an input without labels");
        }
    } else if (const auto* m = std::get_if<ViewPassMessage>(&message)) {
        for (int32_t v : {m->turn, m->x, m->y}) wire::i32(o, v);
        wire::u32(o, m->since);
    } else if (const auto* m = std::get_if<InputDoneMessage>(&message)) {
        if (m->slot < 0 || m->slot >= kPlayerSlots) throw std::length_error("protocol: input slot out of range");
        wire::u8(o, uint8_t(m->slot));
        wire::u64(o, m->revision);
    } else if (const auto* m = std::get_if<TickMessage>(&message)) {
        for (uint32_t v : {m->hostMs, m->presentationMs, m->sceneMs}) wire::u32(o, v);
        wire::u8(o, m->events);
    } else if (const auto* m = std::get_if<ComputerStepMessage>(&message)) {
        if (uint8_t(m->window) >= kComputerWindows || m->op > kComputerStepMaxOp[uint8_t(m->window)]
            || m->flags > kStepFlags)
            throw std::length_error("protocol: computer step out of range");
        wire::u8(o, uint8_t(m->window));
        wire::u8(o, m->op);
        wire::i32(o, m->value);
        wire::i32(o, m->aux);
        wire::u8(o, m->flags);
    }
    const size_t body = o.size() - 4;
    if (body > kMaxFrameBytes) throw std::length_error("protocol: frame too large");
    for (int i = 0; i < 4; ++i) o[size_t(i)] = uint8_t(body >> (8 * i));
    return o;
}

bool ProtocolCodec::decode(const std::vector<uint8_t>& body, const Board& board, const std::vector<Town>& towns,
                           Message& out, std::string& error) {
    auto fail = [&](const char* why) { error = std::string("Protokoll: ") + why; return false; };
    if (body.empty() || body.size() > kMaxFrameBytes) return fail("Rahmengroesse");
    const uint8_t* p = body.data() + 1;
    const uint8_t* end = body.data() + body.size();
    wire::Reader r(p, end);
    bool ok = false;
    // emplace: a PublicState refers to the towns and cannot be assigned, only built.
    auto put = [&](auto&& m) { out.emplace<std::decay_t<decltype(m)>>(std::move(m)); };
    switch (MessageType(body[0])) {
    case MessageType::Hello: {
        HelloMessage m;
        ok = r.u16(m.protocol) && r.u16(m.rules) && r.u16(m.saveFormat);
        for (uint8_t& b : m.exeSha256) ok = ok && r.u8(b);
        ok = ok && r.u64(m.dataFingerprint) && r.str(m.name, kMaxNameBytes) && validUtf8(m.name);
        put(std::move(m));
        break;
    }
    case MessageType::Command: {
        CommandMessage m;
        ok = readCommand(r, m.command);
        put(std::move(m));
        break;
    }
    case MessageType::Ack: {
        AckMessage m;
        uint8_t reason = 0;
        ok = r.i32(m.client, 0, kMaxClient) && r.u64(m.id) && r.flag(m.result.accepted) && r.u8(reason)
             && reason < kRejectionCount && r.u64(m.result.revision) && r.flag(m.result.ruleResult)
             && r.flag(m.result.duplicate);
        m.result.reason = Rejection(reason);
        ok = ok && (m.result.accepted == (m.result.reason == Rejection::None));
        put(std::move(m));
        break;
    }
    case MessageType::Event: {
        EventMessage m;
        uint8_t type = 0;
        ok = r.u8(type) && type <= uint8_t(LogEntry::Type::Rule) && r.u64(m.entry.revision) && r.i32(m.result, -kInt, kInt);
        m.entry.type = LogEntry::Type(type);
        if (ok) switch (m.entry.type) {
            case LogEntry::Type::Command: ok = readCommand(r, m.entry.command); break;
            case LogEntry::Type::Clock: ok = readStep(r, m.entry.step); break;
            case LogEntry::Type::Rule: {
                uint8_t rule = 0;
                ok = r.u8(rule) && rule <= uint8_t(RuleKind::Colorcycle) && r.i32(m.entry.value, -kInt, kInt);
                m.entry.rule = RuleKind(rule);
                break;
            }
            }
        put(std::move(m));
        break;
    }
    case MessageType::PresentationDone: {
        PresentationDoneMessage m;
        ok = r.u64(m.done.pending) && r.i32(m.done.client, 0, kMaxClient);
        put(std::move(m));
        break;
    }
    case MessageType::PublicSnapshot: {
        PublicSnapshotMessage m;
        m.state.emplace(towns);
        ok = r.u64(m.revision) && readState(p, end, board, *m.state);
        put(std::move(m));
        break;
    }
    case MessageType::Notices: {
        NoticesMessage m;
        size_t n = 0;
        ok = r.count(n, kMaxNotices);
        if (ok) m.notices.resize(n);
        for (Notice& notice : m.notices) ok = ok && readNotice(p, end, notice);
        put(std::move(m));
        break;
    }
    case MessageType::SnapshotRequest: {
        SnapshotRequestMessage m;
        ok = r.u64(m.lastRevision) && r.flag(m.resync);
        put(std::move(m));
        break;
    }
    case MessageType::Digest: {
        DigestMessage m;
        ok = r.u64(m.revision) && r.u64(m.digest);
        put(std::move(m));
        break;
    }
    case MessageType::RejoinView: {
        RejoinViewMessage m;
        uint8_t slot = 0;
        ok = r.u8(slot) && slot < kPlayerSlots && r.u8(m.windows) && m.windows <= kRejoinWindows;
        m.slot = slot;
        put(std::move(m));
        break;
    }
    case MessageType::Credential: {
        CredentialMessage m;
        uint8_t slot = 0;
        ok = r.u64(m.session) && m.session != 0 && r.u8(slot) && slot < kRejoinSlots;
        m.slot = slot;
        for (uint8_t& b : m.token) ok = ok && r.u8(b);
        put(std::move(m));
        break;
    }
    case MessageType::JoinResult: {
        JoinResultMessage m;
        uint8_t refusal = 0;
        ok = r.flag(m.accepted) && r.i32(m.peer, 0, kMaxClient) && r.str(m.reason, kMaxReasonBytes)
             && validUtf8(m.reason) && r.u8(refusal) && refusal <= uint8_t(RejoinRefusal::GivenToHost);
        m.refusal = RejoinRefusal(refusal);
        put(std::move(m));
        break;
    }
    case MessageType::SessionEnd:
        ok = true;
        put(SessionEndMessage{});
        break;
    case MessageType::RejoinChallenge: {
        RejoinChallengeMessage m;
        ok = r.u64(m.session) && m.session != 0;
        for (uint8_t& b : m.nonce) ok = ok && r.u8(b);
        put(std::move(m));
        break;
    }
    case MessageType::RejoinProof: {
        RejoinProofMessage m;
        ok = r.flag(m.present);
        if (ok && m.present) {
            uint8_t slot = 0;
            ok = r.u8(slot) && slot < kRejoinSlots;
            m.slot = slot;
            for (uint8_t& b : m.proof) ok = ok && r.u8(b);
        }
        put(std::move(m));
        break;
    }
    case MessageType::Lobby: {
        LobbyMessage m;
        ok = r.i32(m.you, 0, kMaxClient);
        for (LobbySlot& s : m.slots) {
            uint8_t kind = 0;
            ok = ok && r.u8(kind) && kind <= uint8_t(LobbySlotKind::Waiting) && r.i32(s.peer, 0, kMaxClient)
                 && r.str(s.name, kMaxNameBytes) && validUtf8(s.name);
            s.kind = LobbySlotKind(kind);
        }
        ok = ok && r.flag(m.started) && r.flag(m.resumed) && r.flag(m.rejoined);
        put(std::move(m));
        break;
    }
    case MessageType::Mirror: {
        MirrorMessage m;
        uint32_t n = 0;
        ok = r.u64(m.revision) && r.u32(n) && n <= kMaxFrameBytes && size_t(end - p) >= n;
        if (ok) {
            m.text.assign(reinterpret_cast<const char*>(p), n);
            p += n;
            for (char c : m.text) ok = ok && ((c >= 0x20 && c < 0x7F) || c == '\n');
        }
        put(std::move(m));
        break;
    }
    case MessageType::Cues: {
        CuesMessage m;
        size_t n = 0;
        ok = r.count(n, kMaxCues);
        if (ok) m.sounds.resize(n);
        for (SoundCue& s : m.sounds)
            ok = ok && r.i32(s.channel, -1, 7) && r.i32(s.sound, 0, 255) && r.i32(s.loops, 0, 1000)
                 && r.i32(s.afterNotice, -1, 1 << 30) && r.i32(s.pauseMs, 0, 60000);
        ok = ok && r.count(n, kMaxCues);
        if (ok) m.films.resize(n);
        for (FilmCue& f : m.films) {
            ok = ok && r.i32(f.film, 1, 4) && r.i32(f.loops, 1, 100);
            f.sound = filmSound(f.film);
        }
        ok = ok && r.count(n, kMaxCues);
        if (ok) m.music.resize(n);
        for (std::string& s : m.music) {
            ok = ok && r.str(s, 8) && !s.empty();
            for (char c : s) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'));
        }
        put(std::move(m));
        break;
    }
    case MessageType::Show: {
        ShowMessage m;
        ShowState& s = m.show;
        ok = r.i32(s.announceSerial, 0, kInt) && r.i32(s.finishSerial, 0, kInt) && r.i32(s.balanceSerial, 0, kInt)
             && r.flag(s.announceActive) && r.flag(s.finishActive) && r.flag(s.balanceActive)
             && readSlotShow(r, s.slot) && r.i32(s.viewX, -65536, 65536) && r.i32(s.viewY, -65536, 65536)
             && r.flag(s.viewZoom) && r.u32(s.clockMs) && r.u32(s.computerOps) && r.flag(s.views)
             && r.flag(s.animations) && r.u32(s.announceSeed)
             && r.i32(s.ambientX, -1, 65536) && r.i32(s.ambientY, -1, 65536) && r.u32(s.ambientSince);
        AnnounceProgress& a = s.announceProgress;
        ok = ok && r.i32(a.passes, 0, kInt);
        for (int32_t& e : a.entered) ok = ok && r.i32(e, -1, kInt);
        ok = ok && r.u32(a.keys) && r.i32(a.keyPass, -1, kInt) && readCalls(r, a.talk) && readCalls(r, a.cue);
        BalanceProgress& b = s.balanceProgress; // protocol 18
        ok = ok && r.i32(b.passes, 0, kInt);
        for (AnnounceCalls* c : {&b.voice, &b.talk, &b.clicks, &b.escapes, &b.ends}) ok = ok && readCalls(r, *c);
        VictoryProgress& v = s.victoryProgress; // protocol 19
        ok = ok && r.i32(s.finishPasses, 0, kInt) && r.flag(s.victoryActive) && r.i32(v.passes, 0, kInt);
        for (AnnounceCalls* c : {&v.talk, &v.cue, &v.playing}) ok = ok && readCalls(r, *c);
        for (VehicleAnimState& a : s.vehicleAnims)
            ok = ok && r.i32(a.key, -1, VehicleAnimState::kMaxKey) && r.u32(a.start) && r.i32(a.base, 0, 3)
                 && r.i32(a.countdown, -8, 8);
        ok = ok && r.i32(s.filmSerial, 0, kInt) && r.flag(s.filmActive) && r.i32(s.filmFrames, 0, kMaxFilmFrames)
             && r.u16(s.subtitle); // protocol 20
        uint8_t closed = 0, phase = 0; // protocol 21
        ok = ok && r.u8(closed) && closed <= ShowState::kMaxComputerClosed;
        if (ok) s.computerClosed.assign(closed, 0);
        for (size_t i = 0; ok && i < s.computerClosed.size(); ++i)
            ok = r.i32(s.computerClosed[i], i > 0 ? int64_t(s.computerClosed[i - 1]) + 1 : 0, kInt);
        ok = ok && r.flag(s.cycleHeld) && r.u8(phase) && phase <= 9;
        s.cyclePhase = phase;
        DragoAnimState& d = s.dragoAnim; // protocol 22
        ok = ok && r.i32(d.mainRecord, -1, DragoAnimState::kRecords - 1) && r.i32(d.mainFrame, 0, 7)
             && r.i32(d.mainCountdown, -8, 8) && r.i32(d.secondRecord, -1, DragoAnimState::kRecords - 1)
             && r.i32(d.secondFrame, 0, 7) && r.i32(d.secondCountdown, -8, 8) && r.u32(d.pass)
             && r.i32(s.labelTurn, -1, kInt) && r.u8(s.lostSlots) // protocol 24
             && r.i32(s.sceneNotice, -1, kInt) && r.u32(s.sceneStart); // protocol 29
        put(std::move(m));
        break;
    }
    case MessageType::Input: {
        InputMessage m;
        uint8_t slot = 0, kind = 0, anchor = 0, window = 0;
        ok = r.u8(slot) && slot < kPlayerSlots && r.u8(kind) && kind < kInputKinds && r.i32(m.key, -kInt, kInt)
             && r.u16(m.mod) && r.flag(m.repeat) && r.u8(m.button)
             && m.button <= (kind == uint8_t(InputKind::Motion) ? kMotionButtons : 5) && r.u8(m.clicks)
             && r.i32(m.x, -65536, 65536) && r.i32(m.y, -65536, 65536) && r.u8(anchor) && anchor < kInputAnchors
             && r.u8(window) && window < kInputWindows && r.u8(m.control) && m.control < kMaxInputControls
             && r.u16(m.base) && m.base >= 320 && m.base <= kMaxAnchorSize && r.u16(m.w) && m.w <= kMaxAnchorSize
             && r.u16(m.h) && m.h <= kMaxAnchorSize && inputPointValid(InputAnchor(anchor), InputWindow(window), m.w, m.h)
             && r.u64(m.revision)
             && r.i32(m.field, -1, kInt) && r.flag(m.moving) && r.i32(m.notice, -1, kInt)
             && (kind != uint8_t(InputKind::PostedClose) || m.key == 0) // protocol 26
             && (kind != uint8_t(InputKind::Options) || m.key == 0)     // protocol 28
             && (kind != uint8_t(InputKind::SaveLabels) || (m.key >= 0 && m.key < (1 << kSaveLabels)))
             && (kind != uint8_t(InputKind::ShowSkip) || showSkipValid(m.key, m.button, m.x, m.y)) // protocol 30
             && r.u16(m.options) && switchesValid(m.options) && r.flag(m.fromHost);
        if (ok && kind == uint8_t(InputKind::SaveLabels)) {
            m.texts.resize(kSaveLabels);
            for (std::string& t : m.texts) ok = ok && r.str(t, kMaxSaveLabelBytes);
        }
        m.slot = slot;
        m.kind = InputKind(kind);
        m.anchor = InputAnchor(anchor);
        m.window = InputWindow(window);
        put(std::move(m));
        break;
    }
    case MessageType::ViewPass: {
        ViewPassMessage m;
        ok = r.i32(m.turn, 0, kInt) && r.i32(m.x, 0, 65535) && r.i32(m.y, 0, 65535) && r.u32(m.since);
        put(std::move(m));
        break;
    }
    case MessageType::InputDone: {
        InputDoneMessage m;
        uint8_t slot = 0;
        ok = r.u8(slot) && slot < kPlayerSlots && r.u64(m.revision);
        m.slot = slot;
        put(std::move(m));
        break;
    }
    case MessageType::Tick: {
        TickMessage m;
        ok = r.u32(m.hostMs) && r.u32(m.presentationMs) && r.u32(m.sceneMs) && r.flag(m.events);
        put(std::move(m));
        break;
    }
    case MessageType::ComputerStep: {
        ComputerStepMessage m;
        uint8_t window = 0;
        ok = r.u8(window) && window < kComputerWindows && r.u8(m.op) && m.op <= kComputerStepMaxOp[window]
             && r.i32(m.value, -1, 65535) && r.i32(m.aux, -1, 65535) && r.u8(m.flags) && m.flags <= kStepFlags;
        m.window = ComputerWindow(window);
        put(std::move(m));
        break;
    }
    case MessageType::SlotShow: {
        SlotShowMessage m;
        ok = readSlotShow(r, m.slot);
        put(std::move(m));
        break;
    }
    case MessageType::SeatRequest: {
        SeatRequestMessage m;
        uint8_t slot = 0;
        ok = r.u8(slot) && slot < kPlayerSlots;
        m.slot = slot;
        put(std::move(m));
        break;
    }
    case MessageType::Pending: {
        PendingMessage m;
        uint8_t kind = 0;
        ok = r.u64(m.pending) && r.u8(kind) && kind < kClockKinds && r.u64(m.revision);
        m.kind = ClockKind(kind);
        put(std::move(m));
        break;
    }
    default: return fail("unbekannte Nachricht");
    }
    if (!ok) return fail("ungueltiges Feld");
    if (p != end) return fail("ueberzaehlige Bytes");
    return true;
}

HelloMessage ProtocolCodec::hello(const Board& board, const std::vector<Town>& towns, Edition edition,
                                  const std::string& name) {
    HelloMessage h;
    h.rules = uint16_t(kRulesRevision);
    h.saveFormat = uint16_t(kSaveFormat);
    const std::string hex = editionProfile(edition).exeSha256;
    for (size_t i = 0; i < h.exeSha256.size() && 2 * i + 1 < hex.size(); ++i)
        h.exeSha256[i] = uint8_t(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
    h.dataFingerprint = dataFingerprint(board, towns);
    h.name = name.size() > kMaxNameBytes ? name.substr(0, kMaxNameBytes) : name;
    if (!validUtf8(h.name)) h.name.clear();
    return h;
}

std::string ProtocolCodec::mismatch(const HelloMessage& mine, const HelloMessage& theirs) {
    if (theirs.protocol != mine.protocol) return "andere Protokollversion";
    if (theirs.rules != mine.rules) return "andere Regelfassung (kRulesRevision)";
    if (theirs.saveFormat != mine.saveFormat) return "anderes Spielstandformat";
    if (theirs.exeSha256 != mine.exeSha256) return "andere Ausgabe des Spiels (rally.exe)";
    if (theirs.dataFingerprint != mine.dataFingerprint) return "andere Spieldaten (Karte / Staedte)";
    return {};
}

void FrameReader::push(const uint8_t* data, size_t size) {
    if (failed_) return;
    if (offset_ > 0 && offset_ == buffer_.size()) { buffer_.clear(); offset_ = 0; }
    buffer_.insert(buffer_.end(), data, data + size);
}

std::optional<std::vector<uint8_t>> FrameReader::next(bool& ok) {
    ok = !failed_;
    if (failed_ || buffer_.size() - offset_ < 4) return std::nullopt;
    uint32_t length = 0;
    for (int i = 0; i < 4; ++i) length |= uint32_t(buffer_[offset_ + size_t(i)]) << (8 * i);
    if (length == 0 || length > kMaxFrameBytes) {
        failed_ = true;
        ok = false;
        return std::nullopt;
    }
    if (buffer_.size() - offset_ - 4 < length) return std::nullopt;
    std::vector<uint8_t> body(buffer_.begin() + long(offset_ + 4), buffer_.begin() + long(offset_ + 4 + length));
    offset_ += 4 + length;
    if (offset_ > 65536 && offset_ * 2 > buffer_.size()) { // keep the buffer small
        buffer_.erase(buffer_.begin(), buffer_.begin() + long(offset_));
        offset_ = 0;
    }
    return body;
}

bool validUtf8(const std::string& s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const auto* end = p + s.size();
    while (p < end) {
        const unsigned c = *p++;
        if (c < 0x80) continue;
        int more = 0;
        unsigned v = 0;
        if (c >= 0xC2 && c <= 0xDF) { more = 1; v = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { more = 2; v = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { more = 3; v = c & 0x07; }
        else return false;
        if (end - p < more) return false;
        for (int i = 0; i < more; ++i) {
            if ((p[i] & 0xC0) != 0x80) return false;
            v = v << 6 | (p[i] & 0x3F);
        }
        p += more;
        if ((more == 2 && v < 0x800) || (more == 3 && (v < 0x10000 || v > 0x10FFFF)) || (v >= 0xD800 && v <= 0xDFFF))
            return false;
    }
    return true;
}

} // namespace dtvr
