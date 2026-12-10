// SPDX-License-Identifier: GPL-3.0-only
// Protocol 31 (docs/architecture.md "Network game: desync check"): the client's comparison
// of its mirror with the host's digest (MirrorCheck), the Digest / SnapshotRequest.resync
// frames, the digest of a mirror equal on both sides, and over loopback a client whose
// mirror was changed: detected, resynced from the host, equal again; a lasting difference
// stops after kMaxResyncs requests.
#include "mirror_check.hpp"
#include "net_session.hpp"
#include "snapshot.hpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 1;

Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    static constexpr uint16_t odd[6] = {3, 1, 5, 2, 3, 5};
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? odd[size_t(i / 2)] : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 15000 * e + 1000 * i);
            t.entries[size_t(e)].words = {uint16_t(4 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

void checkLogic() {
    MirrorCheck c;
    const auto own = [](uint64_t v) { return [v] { return v; }; };
    bool called = false;
    CHECK(c.check(5, 1, 4, [&] { called = true; return uint64_t(1); }) == MirrorCheck::Verdict::Skipped);
    CHECK(!called && c.skipped() == 1 && c.checked() == 0); // a stale digest is not computed
    CHECK(c.check(5, 7, 5, own(7)) == MirrorCheck::Verdict::Match);
    CHECK(c.takeLog().empty()); // nothing to report
    // A difference: one request until a mirror comes.
    CHECK(c.check(6, 7, 6, own(8)) == MirrorCheck::Verdict::Resync);
    CHECK(c.requested() && c.resyncs() == 1 && c.mismatches() == 1);
    CHECK(c.check(6, 7, 6, own(8)) == MirrorCheck::Verdict::Mismatch); // no second request
    CHECK(c.resyncs() == 1);
    c.mirrorTaken();
    CHECK(c.check(6, 7, 6, own(7)) == MirrorCheck::Verdict::Match);
    std::vector<std::string> log = c.takeLog();
    CHECK(log.size() == 4 && log.back().find("equal") != std::string::npos);
    // A lasting difference: kMaxResyncs requests, then one give-up line and no more requests.
    for (int i = 0; i < MirrorCheck::kMaxResyncs; ++i) {
        CHECK(c.check(10, 1, 10, own(2)) == MirrorCheck::Verdict::Resync);
        c.mirrorTaken();
    }
    CHECK(c.resyncs() == 1 + MirrorCheck::kMaxResyncs);
    CHECK(c.check(10, 1, 10, own(2)) == MirrorCheck::Verdict::GaveUp && c.gaveUp());
    log = c.takeLog();
    CHECK(!log.empty() && log.back().find("no further request") != std::string::npos);
    for (int i = 0; i < 100; ++i) CHECK(c.check(11, 1, 11, own(2)) == MirrorCheck::Verdict::GaveUp);
    CHECK(c.takeLog().empty()); // given up: silent, no endless log either
    CHECK(c.resyncs() == 1 + MirrorCheck::kMaxResyncs);
    // A match resets the count: the next difference is asked for again.
    CHECK(c.check(12, 3, 12, own(3)) == MirrorCheck::Verdict::Match && !c.gaveUp());
    CHECK(c.check(13, 3, 13, own(4)) == MirrorCheck::Verdict::Resync);
    // The digest is SnapshotCodec::hash's function (FNV-1a 64 steps from its basis).
    CHECK(mirrorDigest("") == 1469598103934665603ull);
    CHECK(mirrorDigest("a") == ((1469598103934665603ull ^ uint64_t('a')) * 1099511628211ull));
}

void checkFrames(const Board& board, const std::vector<Town>& towns) {
    const auto roundTrip = [&](const Message& in, Message& out) {
        std::vector<uint8_t> frame = ProtocolCodec::encode(in);
        const std::vector<uint8_t> body(frame.begin() + 4, frame.end());
        std::string error;
        return ProtocolCodec::decode(body, board, towns, out, error);
    };
    Message out;
    CHECK(roundTrip(DigestMessage{77, 0x0123456789abcdefull}, out));
    const auto* d = std::get_if<DigestMessage>(&out);
    CHECK(d && d->revision == 77 && d->digest == 0x0123456789abcdefull);
    CHECK(roundTrip(SnapshotRequestMessage{9, true}, out));
    const auto* r = std::get_if<SnapshotRequestMessage>(&out);
    CHECK(r && r->lastRevision == 9 && r->resync);
    CHECK(roundTrip(SnapshotRequestMessage{9}, out) && !std::get<SnapshotRequestMessage>(out).resync);
    // Truncated, overlong and a flag other than 0 / 1 are refused.
    std::vector<uint8_t> frame = ProtocolCodec::encode(DigestMessage{1, 2});
    std::vector<uint8_t> body(frame.begin() + 4, frame.end());
    std::string error;
    CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(body.begin(), body.end() - 1), board, towns, out, error));
    body.push_back(0);
    CHECK(!ProtocolCodec::decode(body, board, towns, out, error));
    frame = ProtocolCodec::encode(SnapshotRequestMessage{1, true});
    body.assign(frame.begin() + 4, frame.end());
    body.back() = 2;
    CHECK(!ProtocolCodec::decode(body, board, towns, out, error));
    CHECK(kProtocolVersion == 31);
}

// The mirror's digest on both sides: the text the host sends and the client's mirror taken from
// it hash alike, and the mirror made again from the mirror equals the host's (same seed).
void checkDigest(const Board& board, const std::vector<Town>& towns) {
    Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 2, 0, 0, 0, 0, 0}, 2, 5);
    Game mirror(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 1);
    for (int step = 0; step < 40 && g.phase() != Game::Phase::GameOver; ++step) {
        const std::string text = SnapshotCodec::encodeFor(g, 1, uint32_t(step));
        std::string error;
        CHECK(SnapshotCodec::applyMirror(mirror, text, error));
        CHECK(SnapshotCodec::hash(mirror) == mirrorDigest(text));
        CHECK(SnapshotCodec::encodeFor(mirror, 1, 99) == SnapshotCodec::encodeFor(g, 1, 99));
        CHECK(mirrorDigest(SnapshotCodec::encodeFor(g, 1, 3)) == mirrorDigest(SnapshotCodec::encodeFor(g, 1, 3)));
        if (g.phase() == Game::Phase::Roll) g.roll();
        else if (g.phase() == Game::Phase::Move) g.step(Direction::Right);
        else g.endTurn();
        g.finishSpin();
    }
}

struct Loop {
    std::vector<Town> towns;
    Board board = ring(towns);
    Game g{board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 9};
    Game other{board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 2, 0, 0, 0, 0, 0}, 2, 31};
    Game mirror{board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 1};
    Authority au{g, kSession};
    HostClock clock{au, AckPolicy::Network};
    std::unique_ptr<NetTransport> hostNet, clientNet;
    std::unique_ptr<NetHostSession> host;
    std::unique_ptr<NetClientSession> client;
    uint32_t frame = 0;

    Loop() {
        std::string error;
        hostNet = NetTransport::host("127.0.0.1", 0, NetOptions{}, error);
        clientNet = NetTransport::connect("127.0.0.1", hostNet->port(), NetOptions{}, error);
        int peer = -1;
        for (int i = 0; i < 2000 && peer < 0; ++i) {
            std::vector<NetEvent> ev;
            hostNet->poll(ev);
            for (const NetEvent& e : ev)
                if (e.kind == NetEvent::Kind::Connected) peer = e.peer;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        for (int i = 0; i < 2000; ++i) {
            std::vector<NetEvent> ev;
            clientNet->poll(ev);
            if (!ev.empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(peer >= 0 && au.assignRemote(1, peer));
        host = std::make_unique<NetHostSession>(*hostNet, au, clock, g, board, towns, std::vector<std::pair<int, int>>{{peer, 1}});
        host->setPublishInterval(0);
        client = std::make_unique<NetClientSession>(*clientNet, peer, 1, board, towns);
        client->setMirror(&mirror);
    }
    bool pump(const std::function<bool()>& done) {
        for (int i = 0; i < 2000; ++i) {
            host->update();
            client->update();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
    void nextFrame() { host->beginFrame(++frame, 0, 0); }
    void corrupt() { // another valid state than the host's, at the same revision
        std::string error;
        CHECK(SnapshotCodec::applyMirror(mirror, SnapshotCodec::encodeFor(other, 1, 5), error));
    }
    bool equal() { return SnapshotCodec::encodeFor(mirror, 1, 42) == SnapshotCodec::encodeFor(g, 1, 42); }
};

void checkResync() {
    Loop l;
    CHECK(l.pump([&] { return l.client->mirrored() && l.client->mirrorRevision() == l.au.revision(); }));
    l.nextFrame();
    CHECK(l.pump([&] { return l.client->mirrorCheck().checked() == 1; }));
    CHECK(l.client->mirrorCheck().mismatches() == 0 && l.equal());
    // A new revision: its mirror, then the client's state is changed before the digest.
    const uint64_t revision = l.au.revision();
    l.au.setColorcycle(true); // always a new revision (seg5:186A runs again)
    CHECK(l.au.revision() > revision);
    CHECK(l.pump([&] { return l.client->mirrorRevision() == l.au.revision(); }));
    l.corrupt();
    CHECK(!l.equal());
    const uint32_t shows = l.client->showCount();
    l.nextFrame();
    CHECK(l.pump([&] { return l.client->mirrorCheck().mismatches() == 1; }));
    CHECK(l.client->mirrorCheck().resyncs() == 1);
    // The host sends this client's mirror again (no new revision, no show), the next frame's
    // digest matches.
    CHECK(l.pump([&] { return l.host->resyncsSent() == 1 && !l.client->mirrorCheck().requested(); }));
    CHECK(l.equal() && l.client->mirrorRevision() == l.au.revision());
    l.nextFrame();
    CHECK(l.pump([&] { return l.client->mirrorCheck().checked() == 3; }));
    CHECK(l.client->mirrorCheck().mismatches() == 1);
    CHECK(l.client->showCount() == shows); // the resync sends no show again
    const std::vector<std::string> log = l.client->takeCheckLog();
    CHECK(log.size() == 3 && log.front().find("differs") != std::string::npos
          && log.back().find("equal") != std::string::npos);

    // A lasting difference (every mirror changed again): kMaxResyncs requests, then none.
    for (int i = 0; i < 12; ++i) {
        l.au.setColorcycle(i % 2 == 0);
        CHECK(l.pump([&] { return l.client->mirrorRevision() == l.au.revision(); }));
        l.corrupt();
        l.nextFrame();
        const uint64_t before = l.client->mirrorCheck().checked();
        CHECK(l.pump([&] { return l.client->mirrorCheck().checked() == before + 1; }));
        l.pump([&] { return !l.client->mirrorCheck().requested(); });
    }
    CHECK(l.client->mirrorCheck().resyncs() == 1 + MirrorCheck::kMaxResyncs);
    CHECK(l.host->resyncsSent() == 1 + MirrorCheck::kMaxResyncs && l.client->mirrorCheck().gaveUp());
    CHECK(!l.client->lost());
}

} // namespace

int main() {
    checkLogic();
    std::vector<Town> towns;
    const Board board = ring(towns);
    checkFrames(board, towns);
    checkDigest(board, towns);
    checkResync();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
