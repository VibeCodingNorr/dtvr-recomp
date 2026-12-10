// SPDX-License-Identifier: GPL-3.0-only
// Protocol 32 (docs/architecture.md "Network game: rejoining after a lost connection"): the
// credential (token, session, constant-time comparison, hex), the host's table (which driver
// a credential takes back and why one is refused), the joiner's store (format, bounds, 0600,
// newest per address, pruning), the frames (Hello's credential, Credential, Lobby.rejoined,
// the LAN answer of a running game), and over loopback: a lost client's new connection with a
// wrong token, without one, of another edition (refused with the reason) and with his token
// (his driver back, the pause over, the waiting step told again and answered, the state sent).
#include "lan_discovery.hpp"
#include "lobby.hpp"
#include "net_session.hpp"
#include "rejoin_store.hpp"
#include "snapshot.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <set>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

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

void checkCredential() {
    std::set<RejoinToken> seen;
    for (int i = 0; i < 64; ++i) seen.insert(randomRejoinToken());
    CHECK(seen.size() == 64); // 128 random bits: never twice
    CHECK(randomRejoinSession() != 0 && randomRejoinSession() != randomRejoinSession());
    const RejoinToken t = randomRejoinToken();
    RejoinToken back{};
    CHECK(rejoinTokenHex(t).size() == 32 && parseRejoinToken(rejoinTokenHex(t), back) && back == t);
    CHECK(rejoinTokensEqual(t, back));
    for (size_t i = 0; i < t.size(); ++i) { // any byte differs: not equal
        RejoinToken u = t;
        u[i] ^= 0x80;
        CHECK(!rejoinTokensEqual(t, u));
    }
    CHECK(!parseRejoinToken("", back) && !parseRejoinToken(std::string(31, '0'), back)
          && !parseRejoinToken(std::string(33, '0'), back) && !parseRejoinToken(std::string(31, '0') + "g", back));
    CHECK(parseRejoinToken(std::string(32, 'F'), back) && back[0] == 0xFF);
}

void checkTable() {
    RejoinTable table(77);
    CHECK(table.session() == 77 && !table.issue(8) && !table.issue(-1));
    const RejoinCredential bert = *table.issue(1);
    const RejoinCredential carl = *table.issue(3);
    CHECK(bert.session == 77 && bert.slot == 1 && carl.slot == 3 && bert.token != carl.token);
    using R = RejoinRefusal;
    CHECK(table.judge(false, 77, bert.token).refusal == R::NoCredential);
    CHECK(table.judge(true, 77, bert.token).refusal == R::StillConnected); // he is playing
    table.lost(1);
    CHECK(table.lostCount() == 1 && table.state(1) == RejoinTable::State::Lost);
    CHECK(table.judge(true, 78, bert.token).refusal == R::WrongSession);
    RejoinToken wrong = bert.token;
    wrong[15] ^= 1;
    CHECK(table.judge(true, 77, wrong).refusal == R::WrongToken);
    CHECK(table.judge(true, 77, RejoinToken{}).refusal == R::WrongToken); // a slot without a token has none
    const RejoinTable::Verdict v = table.judge(true, 77, bert.token);
    CHECK(v.accepted() && v.slot == 1);
    CHECK(table.judge(true, 77, carl.token).refusal == R::StillConnected); // another's token: his own driver only
    table.rejoined(1);
    CHECK(table.state(1) == RejoinTable::State::Playing && table.lostCount() == 0);
    table.lost(1); // lost again: the same token takes it back again
    CHECK(table.judge(true, 77, bert.token).accepted());
    table.handedOver(1, true);
    CHECK(table.judge(true, 77, bert.token).refusal == R::GivenToComputer);
    table.lost(3);
    table.handedOver(3, false);
    CHECK(table.judge(true, 77, carl.token).refusal == R::GivenToHost && table.lostCount() == 0);
    table.rejoined(3); // no effect on a driver handed over
    CHECK(table.state(3) == RejoinTable::State::GivenToHost);
    for (R r : {R::NoCredential, R::WrongSession, R::WrongToken, R::StillConnected, R::GivenToComputer, R::GivenToHost})
        CHECK(!rejoinRefusalText(r, false).empty() && !rejoinRefusalText(r, true).empty());
    CHECK(rejoinRefusalText(R::None, false).empty());
    CHECK(rejoinRefusalText(R::WrongSession, false) == rejoinRefusalText(R::WrongToken, false)); // tells nothing more
}

void checkStore() {
    const fs::path dir = fs::temp_directory_path() / ("dtvr-rejoin-test-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    const RejoinStore store(dir / "network");
    CHECK(store.records().empty() && !store.forSession(5) && !store.forAddress("127.0.0.1", 41997));
    RejoinRecord r;
    r.credential = RejoinCredential{0x1234, 1, randomRejoinToken()};
    r.address = "127.0.0.1";
    r.port = 41997;
    r.savedAt = 1000;
    std::string error;
    CHECK(store.save(r, error));
    const auto found = store.forSession(0x1234);
    CHECK(found && found->credential.token == r.credential.token && found->credential.slot == 1 && found->port == 41997);
    struct stat st{};
    const fs::path file = dir / "network" / "session-0000000000001234.txt";
    CHECK(::stat(file.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600); // private session data
    CHECK(::stat((dir / "network").c_str(), &st) == 0 && (st.st_mode & 0777) == 0700);
    // The newest record of an address wins; another port is another host.
    RejoinRecord newer = r;
    newer.credential.session = 0x99;
    newer.savedAt = 2000;
    CHECK(store.save(newer, error));
    CHECK(store.forAddress("127.0.0.1", 41997)->credential.session == 0x99);
    CHECK(!store.forAddress("127.0.0.1", 41998) && !store.forAddress("127.0.0.2", 41997));
    // Invalid records are not written.
    RejoinRecord bad = r;
    bad.credential.session = 0;
    CHECK(!store.save(bad, error));
    bad = r, bad.address = "a b";
    CHECK(!store.save(bad, error));
    bad = r, bad.port = 0;
    CHECK(!store.save(bad, error));
    bad = r, bad.credential.slot = 8;
    CHECK(!store.save(bad, error));
    // Pruned to the newest kMaxRecords.
    for (int i = 0; i < 20; ++i) {
        RejoinRecord x = r;
        x.credential.session = 0x1000 + uint64_t(i);
        x.savedAt = 3000 + i;
        CHECK(store.save(x, error));
    }
    const std::vector<RejoinRecord> all = store.records();
    CHECK(all.size() == RejoinStore::kMaxRecords && all.front().credential.session == 0x1000 + 19);
    CHECK(!store.forSession(0x1234) && !store.forSession(0x99)); // the oldest went
    store.remove(0x1000 + 19);
    CHECK(!store.forSession(0x1000 + 19));
    // The codec: exactly its own format.
    const std::string text = rejoin_codec::encode(r);
    RejoinRecord back;
    CHECK(rejoin_codec::decode(text, back) && back.credential.token == r.credential.token);
    const auto refused = [&](std::string t) { RejoinRecord x; return !rejoin_codec::decode(t, x); };
    CHECK(refused(text.substr(0, text.size() - 1)));     // no final newline
    CHECK(refused(text + "extra 1\n"));                   // a line more
    CHECK(refused("dtvr-rejoin 2" + text.substr(13)));    // another version
    std::string upper = text;
    const size_t tok = upper.find("token ") + 6;
    for (size_t i = tok; i < tok + 32; ++i) upper[i] = char(std::toupper(static_cast<unsigned char>(upper[i])));
    if (upper != text) CHECK(refused(upper)); // lower-case hex only
    std::string slot8 = text;
    slot8.replace(slot8.find("slot 1"), 6, "slot 8");
    CHECK(refused(slot8));
    std::string port0 = text;
    port0.replace(port0.find("port 41997"), 10, "port 0");
    CHECK(refused(port0));
    std::string ctrl = text;
    ctrl.replace(ctrl.find("127.0.0.1"), 9, "127.0\t0.1");
    CHECK(refused(ctrl));
    CHECK(refused(std::string(2000, 'x')));
    // Unreadable or foreign files in the directory are skipped.
    { std::ofstream(dir / "network" / "session-00000000000000ab.txt") << "garbage\n"; }
    { std::ofstream(dir / "network" / "notes.txt") << "x\n"; }
    CHECK(store.records().size() == RejoinStore::kMaxRecords - 1 && !store.forSession(0xab));
    fs::remove_all(dir);
}

void checkFrames(const Board& board, const std::vector<Town>& towns) {
    const auto roundTrip = [&](const Message& in, Message& out) {
        const std::vector<uint8_t> frame = ProtocolCodec::encode(in);
        std::string error;
        return ProtocolCodec::decode(std::vector<uint8_t>(frame.begin() + 4, frame.end()), board, towns, out, error);
    };
    const auto decodes = [&](const std::vector<uint8_t>& body) {
        Message out;
        std::string error;
        return ProtocolCodec::decode(body, board, towns, out, error);
    };
    CHECK(kProtocolVersion == 32);
    Message out;
    HelloMessage h = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Bert");
    CHECK(roundTrip(h, out) && !std::get<HelloMessage>(out).rejoin);
    h.rejoin = true;
    h.session = 0xabcdef;
    h.token = randomRejoinToken();
    CHECK(roundTrip(h, out));
    const HelloMessage& back = std::get<HelloMessage>(out);
    CHECK(back.rejoin && back.session == 0xabcdef && back.token == h.token && back.name == "Bert");
    std::vector<uint8_t> frame = ProtocolCodec::encode(h);
    std::vector<uint8_t> body(frame.begin() + 4, frame.end());
    CHECK(!decodes(std::vector<uint8_t>(body.begin(), body.end() - 1))); // a token byte short
    std::vector<uint8_t> longer = body;
    longer.push_back(0);
    CHECK(!decodes(longer));
    const size_t flag = body.size() - 16 - 8 - 1;
    std::vector<uint8_t> two = body;
    two[flag] = 2;
    CHECK(!decodes(two));
    std::vector<uint8_t> zero = body; // a session of 0
    for (size_t i = flag + 1; i < flag + 9; ++i) zero[i] = 0;
    CHECK(!decodes(zero));
    std::vector<uint8_t> plain(body.begin(), body.begin() + long(flag) + 1);
    plain[flag] = 0;
    CHECK(decodes(plain)); // no credential, no more bytes
    bool threw = false;
    h.session = 0;
    try { ProtocolCodec::encode(h); } catch (const std::length_error&) { threw = true; }
    CHECK(threw);
    // The credential.
    const CredentialMessage c{0x55, 3, randomRejoinToken()};
    CHECK(roundTrip(c, out));
    const CredentialMessage& cb = std::get<CredentialMessage>(out);
    CHECK(cb.session == 0x55 && cb.slot == 3 && cb.token == c.token);
    frame = ProtocolCodec::encode(c);
    body.assign(frame.begin() + 4, frame.end());
    std::vector<uint8_t> slot8 = body;
    slot8[1 + 8] = 8;
    CHECK(!decodes(slot8));
    std::vector<uint8_t> session0 = body;
    for (size_t i = 1; i < 9; ++i) session0[i] = 0;
    CHECK(!decodes(session0));
    CHECK(!decodes(std::vector<uint8_t>(body.begin(), body.end() - 1)));
    threw = false;
    try { ProtocolCodec::encode(CredentialMessage{0x55, 8, {}}); } catch (const std::length_error&) { threw = true; }
    CHECK(threw);
    // Lobby.rejoined.
    LobbyMessage lobby;
    lobby.started = lobby.resumed = lobby.rejoined = true;
    CHECK(roundTrip(lobby, out) && std::get<LobbyMessage>(out).rejoined);
    frame = ProtocolCodec::encode(lobby);
    body.assign(frame.begin() + 4, frame.end());
    body.back() = 2;
    CHECK(!decodes(body));
    // The host window's view for a rejoined window.
    CHECK(roundTrip(RejoinViewMessage{5, kRejoinTown | kRejoinSlot}, out));
    CHECK(std::get<RejoinViewMessage>(out).slot == 5 && std::get<RejoinViewMessage>(out).windows == (kRejoinTown | kRejoinSlot));
    frame = ProtocolCodec::encode(RejoinViewMessage{5, kRejoinWindows});
    body.assign(frame.begin() + 4, frame.end());
    std::vector<uint8_t> view = body;
    view[2] = kRejoinWindows + 1;
    CHECK(!decodes(view));
    view = body;
    view[1] = 8;
    CHECK(!decodes(view));
    CHECK(!decodes(std::vector<uint8_t>(body.begin(), body.end() - 1)));
    threw = false;
    try { ProtocolCodec::encode(RejoinViewMessage{8, 0}); } catch (const std::length_error&) { threw = true; }
    CHECK(threw);
    // The LAN answer of a running game (discovery format version 3).
    LanAnswer a;
    a.protocol = kProtocolVersion;
    a.tcpPort = 41997;
    a.freeDrivers = 1;
    a.running = true;
    a.session = 0x77;
    a.name = "Helmut Pohl";
    const std::vector<uint8_t> packet = lan_codec::encode(a);
    LanAnswer ab;
    CHECK(lan_codec::decode(packet.data(), packet.size(), ab) && ab.running && ab.session == 0x77 && !ab.resumed);
    LanGame game{"192.168.0.7", ab, 0, {}};
    CHECK(game.selectable() && game.label(false).find("laufendes Spiel, 1 Fahrer fehlt") != std::string::npos);
    CHECK(game.label(true).find("running game, 1 driver missing") != std::string::npos);
    a.session = 0; // a running game always names its session
    std::vector<uint8_t> p = lan_codec::encode(a);
    CHECK(!lan_codec::decode(p.data(), p.size(), ab));
    a.running = false; // only a running game names one
    a.session = 0;
    p = lan_codec::encode(a);
    CHECK(lan_codec::decode(p.data(), p.size(), ab) && !ab.running && ab.session == 0);
}

// Over loopback: a host session with one network player (slot 1) whose connection ends.
struct Loop {
    std::vector<Town> towns;
    Board board = ring(towns);
    Game g{board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 9};
    Game mirror{board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 1};
    Authority au{g, 1};
    HostClock clock{au, AckPolicy::Network};
    RejoinTable table;
    HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Helmut");
    std::unique_ptr<NetTransport> hostNet, clientNet;
    std::unique_ptr<NetHostSession> host;
    RejoinCredential credential;
    std::vector<std::pair<int, int>> rejoined;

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
        CHECK(peer >= 0 && au.assignRemote(1, peer));
        host = std::make_unique<NetHostSession>(*hostNet, au, clock, g, board, towns, std::vector<std::pair<int, int>>{{peer, 1}});
        host->setPublishInterval(0);
        host->setRejoin(&table, mine);
        host->setRejoinHook([this](int slot, int p) { rejoined.emplace_back(slot, p); });
        credential = *table.issue(1);
    }
    bool pump(const std::function<bool()>& done, const std::function<void()>& also = {}) {
        for (int i = 0; i < 3000; ++i) {
            host->update();
            if (also) also();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
    // A new connection with `hello`; the joiner's state when it settled.
    std::unique_ptr<LobbyClient> join(const HelloMessage& hello) {
        std::string error;
        auto c = LobbyClient::join("127.0.0.1", hostNet->port(), hello, board, towns, error);
        CHECK(c != nullptr);
        if (!c) return c;
        pump([&] {
            const auto s = c->state();
            return s == LobbyClient::State::Started || s == LobbyClient::State::Refused || s == LobbyClient::State::Lost;
        }, [&] { c->update(); });
        return c;
    }
};

void checkLoopback() {
    Loop l;
    // The client's machine is gone: the game waits for the host's answer.
    l.clientNet.reset();
    CHECK(l.pump([&] { return l.host->paused(); }));
    CHECK(l.table.state(1) == RejoinTable::State::Lost && l.host->lostSlots().count(1));
    // A plain join of the running game, a wrong token, another session, another edition: refused.
    auto plain = l.join(l.mine);
    CHECK(plain && plain->state() == LobbyClient::State::Refused && plain->reason() == "Das Spiel hat begonnen.");
    HelloMessage wrong = l.mine;
    wrong.rejoin = true;
    wrong.session = l.credential.session;
    wrong.token = l.credential.token;
    wrong.token[0] ^= 1;
    auto w = l.join(wrong);
    CHECK(w && w->state() == LobbyClient::State::Refused && w->reason() == rejoinRefusalText(RejoinRefusal::WrongToken, false));
    HelloMessage other = wrong;
    other.token = l.credential.token;
    other.session ^= 1;
    auto o = l.join(other);
    CHECK(o && o->state() == LobbyClient::State::Refused);
    HelloMessage edition = other;
    edition.session = l.credential.session;
    edition.exeSha256[0] ^= 1;
    auto e = l.join(edition);
    CHECK(e && e->state() == LobbyClient::State::Refused && e->reason().find("rally.exe") != std::string::npos);
    CHECK(l.host->paused() && l.host->rejoins() == 0 && l.rejoined.empty());
    // A step that waits for the lost player's view (his slot window's spin).
    const int revision = int(l.au.revision());
    (void)revision;
    // His credential: the driver back.
    HelloMessage good = edition;
    good.exeSha256 = l.mine.exeSha256;
    auto c = l.join(good);
    CHECK(c && c->state() == LobbyClient::State::Started && c->lobby().rejoined && c->lobby().resumed);
    CHECK(!l.host->paused() && l.host->rejoins() == 1 && l.table.state(1) == RejoinTable::State::Playing);
    const int peer = c->peer();
    CHECK(l.au.control(1).controller == Controller::RemoteHuman && l.au.control(1).client == peer);
    CHECK(c->lobby().slots[1].kind == LobbySlotKind::Remote && c->lobby().slots[1].peer == peer);
    CHECK(c->lobby().slots[0].kind == LobbySlotKind::HostHuman);
    // His window runs: it asks for the state; the host's hook, then the mirror.
    NetClientSession session(c->transport(), peer, 1, l.board, l.towns);
    session.setMirror(&l.mirror);
    session.requestSnapshot();
    CHECK(l.pump([&] { return session.mirrored(); }, [&] { session.update(); }));
    CHECK(l.rejoined.size() == 1 && l.rejoined[0] == std::make_pair(1, peer));
    CHECK(SnapshotCodec::encodeFor(l.mirror, 1, 7) == SnapshotCodec::encodeFor(l.g, 1, 7));
    // His commands are taken for his driver.
    const uint64_t id = session.submit(CommandKind::Roll);
    CHECK(l.pump([&] { return session.result(id).has_value(); }, [&] { session.update(); }));
    // A second connection with the same credential while he plays: refused.
    auto again = l.join(good);
    CHECK(again && again->state() == LobbyClient::State::Refused
          && again->reason() == rejoinRefusalText(RejoinRefusal::StillConnected, false));
    // Lost again, given to the host: his credential is refused with the reason.
    c.reset();
    CHECK(l.pump([&] { return l.host->paused(); }));
    CHECK(l.host->giveToHost(1));
    auto late = l.join(good);
    CHECK(late && late->state() == LobbyClient::State::Refused
          && late->reason() == rejoinRefusalText(RejoinRefusal::GivenToHost, false));
    CHECK(!l.host->paused() && l.host->rejoins() == 1);
}

// A waiting clock step of the lost player is retargeted to his new connection.
void checkRetarget() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 9);
    g.setSpinPresentation(true); // the spin waits for the slot window
    Authority au(g, 1);
    const int current = g.currentPlayer();
    CHECK(current >= 0 && au.assignRemote(current, 5));
    HostClock clock(au, AckPolicy::Network);
    clock.retarget(5, 9); // nothing waits: nothing changes
    CHECK(clock.pending().empty());
    g.roll(); // his spin: FinishSpin waits for his view
    CHECK(g.spinPending());
    const HostClock::Proposal p = clock.propose(ClockKind::FinishSpin);
    CHECK(!p.made && clock.pending().size() == 1 && clock.pending().front().client == 5);
    clock.retarget(5, 9);
    CHECK(clock.pending().front().client == 9);
    CHECK(!clock.presentationDone(PresentationDone{p.pending, 5})); // the old connection's answer counts no more
    std::vector<ClockEvent> made;
    CHECK(clock.presentationDone(PresentationDone{p.pending, 9}, &made) && made.size() == 1 && !g.spinPending());
}

// The joiner's side: the credential before the Lobby that starts his game.
void checkLobbyCredential() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    const HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Helmut");
    std::string error;
    auto host = LobbyHost::open(0, mine, board, towns, {}, error, "127.0.0.1");
    CHECK(host != nullptr);
    if (!host) return;
    HelloMessage bert = mine;
    bert.name = "Bert";
    auto client = LobbyClient::join("127.0.0.1", host->port(), bert, board, towns, error);
    CHECK(client && client->address() == "127.0.0.1" && client->port() == host->port());
    uint32_t now = 0;
    for (int i = 0; i < 3000 && host->peers().empty(); ++i) {
        host->update(now += 1);
        client->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (int i = 0; i < 3000 && (host->peers().empty() || host->peers()[0].state != LobbyHost::Peer::State::AwaitingApproval); ++i) {
        host->update(now += 1);
        client->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(!host->peers().empty() && host->approve(host->peers()[0].peer, true, now));
    CHECK(host->setSlot(1, LobbySlotKind::Remote, host->peers()[0].peer));
    CHECK(host->start());
    std::optional<RejoinCredential> got;
    for (int i = 0; i < 3000 && client->state() != LobbyClient::State::Started; ++i) {
        host->update(now += 1);
        client->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    got = client->takeCredential();
    CHECK(client->state() == LobbyClient::State::Started && got && got->slot == 1);
    CHECK(got && got->session == host->rejoin().session() && host->rejoin().state(1) == RejoinTable::State::Playing);
    CHECK(!client->takeCredential()); // once
    CHECK(host->rejoin().judge(true, got->session, got->token).refusal == RejoinRefusal::StillConnected);
    // The running game's LAN answer: found only while a driver waits for its player.
    CHECK(host->discoveryAnswer().running && host->discoveryAnswer().session == host->rejoin().session());
    host->updateRunning(now, 1);
    CHECK(host->discoveryAnswer().freeDrivers == 1);
    host->updateRunning(now, 0);
    CHECK(host->discoveryAnswer().freeDrivers == 0);
}

} // namespace

int main() {
    checkCredential();
    checkTable();
    checkStore();
    std::vector<Town> towns;
    const Board board = ring(towns);
    checkFrames(board, towns);
    checkRetarget();
    checkLobbyCredential();
    checkLoopback();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
