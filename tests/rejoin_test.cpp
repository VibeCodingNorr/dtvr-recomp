// SPDX-License-Identifier: GPL-3.0-only
// Protocol 32 (docs/architecture.md "Network game: rejoining after a lost connection"): the
// credential (token, session, constant-time comparison, hex), HMAC-SHA256 against RFC 4231,
// the proof, the host's table (which proof takes a driver back and why one is refused), the
// joiner's store (format, bounds, 0600, newest per address, pruning, no data directory), the
// frames (Credential, RejoinChallenge / RejoinProof, JoinResult.refusal, Lobby.rejoined, the
// LAN answer of a running game), a false host with the game's session that learns no usable
// token, and over loopback: a lost client's new connection with a wrong token, without one,
// of another edition (refused with the reason) and with his token (his driver back, the pause
// over, the state sent).
#include "lan_discovery.hpp"
#include "lobby.hpp"
#include "net_session.hpp"
#include "rejoin_store.hpp"
#include "sha256.hpp"
#include "snapshot.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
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

std::vector<uint8_t> bytes(const std::string& hex) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(uint8_t(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return out;
}

std::string hexOf(const Sha256Digest& d) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (uint8_t b : d) {
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

// RFC 4231 test cases 1, 2, 3, 4, 6 and 7 (HMAC-SHA-256).
void checkHmac() {
    const auto mac = [](const std::vector<uint8_t>& key, const std::vector<uint8_t>& data) {
        return hexOf(hmacSha256(key.data(), key.size(), data.data(), data.size()));
    };
    const auto text = [](const std::string& t) { return std::vector<uint8_t>(t.begin(), t.end()); };
    CHECK(mac(std::vector<uint8_t>(20, 0x0b), text("Hi There"))
          == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    CHECK(mac(text("Jefe"), text("what do ya want for nothing?"))
          == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    CHECK(mac(std::vector<uint8_t>(20, 0xaa), std::vector<uint8_t>(50, 0xdd))
          == "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe");
    CHECK(mac(bytes("0102030405060708090a0b0c0d0e0f10111213141516171819"), std::vector<uint8_t>(50, 0xcd))
          == "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b");
    CHECK(mac(std::vector<uint8_t>(131, 0xaa), text("Test Using Larger Than Block-Size Key - Hash Key First"))
          == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    CHECK(mac(std::vector<uint8_t>(131, 0xaa),
              text("This is a test using a larger than block-size key and a larger than block-size data. The key "
                   "needs to be hashed before being used by the HMAC algorithm."))
          == "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2");
    CHECK(hexOf(sha256(nullptr, 0)) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

void checkTable() {
    RejoinTable table(77);
    CHECK(table.session() == 77 && !table.issue(8) && !table.issue(-1));
    const RejoinCredential bert = *table.issue(1);
    const RejoinCredential carl = *table.issue(3);
    CHECK(bert.session == 77 && bert.slot == 1 && carl.slot == 3 && bert.token != carl.token);
    const RejoinNonce n = randomRejoinNonce();
    CHECK(n != randomRejoinNonce());
    const RejoinProof proof = rejoinProof(bert.token, n, 77, 1);
    CHECK(proof != rejoinProof(bert.token, randomRejoinNonce(), 77, 1)); // another nonce
    CHECK(proof != rejoinProof(bert.token, n, 78, 1) && proof != rejoinProof(bert.token, n, 77, 2));
    CHECK(rejoinProofsEqual(proof, rejoinProof(bert.token, n, 77, 1)));
    using R = RejoinRefusal;
    CHECK(table.prove(1, n, proof).refusal == R::StillConnected); // he is playing
    table.lost(1);
    CHECK(table.lostCount() == 1 && table.state(1) == RejoinTable::State::Lost);
    RejoinToken wrong = bert.token;
    wrong[15] ^= 1;
    CHECK(table.prove(1, n, rejoinProof(wrong, n, 77, 1)).refusal == R::WrongToken);
    CHECK(table.prove(1, n, rejoinProof(bert.token, n, 78, 1)).refusal == R::WrongToken); // another session's
    CHECK(table.prove(1, randomRejoinNonce(), proof).refusal == R::WrongToken);        // a replayed answer
    CHECK(table.prove(2, n, rejoinProof(RejoinToken{}, n, 77, 2)).refusal == R::WrongToken); // no token there
    CHECK(table.prove(8, n, proof).refusal == R::WrongToken && table.prove(-1, n, proof).refusal == R::WrongToken);
    CHECK(table.prove(3, n, rejoinProof(bert.token, n, 77, 3)).refusal == R::WrongToken); // his token, another driver
    const RejoinTable::Verdict v = table.prove(1, n, proof);
    CHECK(v.accepted() && v.slot == 1);
    CHECK(table.prove(3, n, rejoinProof(carl.token, n, 77, 3)).refusal == R::StillConnected);
    table.rejoined(1);
    CHECK(table.state(1) == RejoinTable::State::Playing && table.lostCount() == 0);
    table.lost(1); // lost again: the same token takes it back again
    CHECK(table.prove(1, n, proof).accepted());
    table.handedOver(1, true);
    CHECK(table.prove(1, n, proof).refusal == R::GivenToComputer);
    table.lost(3);
    table.handedOver(3, false);
    CHECK(table.prove(3, n, rejoinProof(carl.token, n, 77, 3)).refusal == R::GivenToHost && table.lostCount() == 0);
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
    const RejoinStore store(dir / "network", 10000); // the records below are of 1970: fresh then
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
    // Numbers beyond int64 are refused, not overflowed (19 digits).
    std::string huge = text;
    huge.replace(huge.find("saved 1000"), 10, "saved 9999999999999999999");
    CHECK(refused(huge));
    std::string max = text;
    max.replace(max.find("saved 1000"), 10, "saved 9223372036854775807");
    CHECK(!refused(max));
    // An orphaned or planted temporary file is never written through (it may be a link).
    const fs::path target = dir / "elsewhere.txt";
    { std::ofstream(target) << "keep\n"; }
    const fs::path temp = dir / "network" / "session-0000000000000777.txt.tmp";
    fs::create_symlink(target, temp);
    RejoinRecord linked = r;
    linked.credential.session = 0x777;
    linked.savedAt = 9000;
    CHECK(store.save(linked, error) && store.forSession(0x777));
    std::string kept;
    { std::ifstream in(target); std::getline(in, kept); }
    CHECK(kept == "keep" && !fs::exists(fs::symlink_status(temp)));
    CHECK(::stat((dir / "network" / "session-0000000000000777.txt").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
    // A record that is a link is not read.
    fs::create_symlink(dir / "network" / "session-0000000000000777.txt", dir / "network" / "session-0000000000000778.txt");
    CHECK(!store.forSession(0x778));
    // A record older than kMaxAgeSeconds is not read, and goes at the next save.
    const int64_t now = int64_t(std::time(nullptr));
    const RejoinStore aged(dir / "network", now);
    RejoinRecord old = r;
    old.credential.session = 0x0aa;
    old.savedAt = now - RejoinStore::kMaxAgeSeconds - 1;
    CHECK(RejoinStore(dir / "network", old.savedAt).save(old, error)); // fresh when it was written
    CHECK(!aged.forSession(0x0aa) && fs::exists(dir / "network" / "session-00000000000000aa.txt"));
    old.credential.session = 0x0ab;
    old.savedAt = now - RejoinStore::kMaxAgeSeconds + 60;
    CHECK(aged.save(old, error) && aged.forSession(0x0ab)); // a day short of the age: read
    CHECK(!fs::exists(dir / "network" / "session-00000000000000aa.txt")); // pruned at that save
    CHECK(!RejoinStore(dir / "network", now + 8 * 24 * 3600).forSession(0x0ab)); // a week later
    // Without a data directory nothing is stored, nothing is read.
    const RejoinStore none{fs::path()};
    CHECK(!none.save(r, error) && none.records().empty() && !none.forSession(0x1234));
    none.remove(0x1234);
    fs::remove_all(dir);
}

// The default directory: an absolute XDG_DATA_HOME, else HOME, else none (never relative).
void checkDefaultDirectory() {
    const char* oldXdg = std::getenv("XDG_DATA_HOME");
    const char* oldHome = std::getenv("HOME");
    const std::string xdg = oldXdg ? oldXdg : "", home = oldHome ? oldHome : "";
    ::setenv("XDG_DATA_HOME", "/x/data", 1);
    CHECK(defaultRejoinDirectory() == fs::path("/x/data/dtvr-recomp/network"));
    ::setenv("XDG_DATA_HOME", "relative", 1);
    ::setenv("HOME", "/h", 1);
    CHECK(defaultRejoinDirectory() == fs::path("/h/.local/share/dtvr-recomp/network"));
    ::unsetenv("XDG_DATA_HOME");
    ::unsetenv("HOME");
    CHECK(defaultRejoinDirectory().empty());
    ::setenv("HOME", "rel", 1);
    CHECK(defaultRejoinDirectory().empty());
    if (oldXdg) ::setenv("XDG_DATA_HOME", xdg.c_str(), 1); else ::unsetenv("XDG_DATA_HOME");
    if (oldHome) ::setenv("HOME", home.c_str(), 1); else ::unsetenv("HOME");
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
    // The Hello carries nothing of a credential (a lobby learns nothing of it).
    const HelloMessage h = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Bert");
    CHECK(roundTrip(h, out) && std::get<HelloMessage>(out).name == "Bert");
    std::vector<uint8_t> frame = ProtocolCodec::encode(h);
    std::vector<uint8_t> body(frame.begin() + 4, frame.end());
    std::vector<uint8_t> longer = body;
    longer.push_back(0);
    CHECK(!decodes(longer));
    // The challenge and the proof.
    const RejoinChallengeMessage ch{0xabcdef, randomRejoinNonce()};
    CHECK(roundTrip(ch, out) && std::get<RejoinChallengeMessage>(out).session == 0xabcdef
          && std::get<RejoinChallengeMessage>(out).nonce == ch.nonce);
    frame = ProtocolCodec::encode(ch);
    body.assign(frame.begin() + 4, frame.end());
    CHECK(!decodes(std::vector<uint8_t>(body.begin(), body.end() - 1)));
    std::vector<uint8_t> zero = body;
    for (size_t i = 1; i < 9; ++i) zero[i] = 0;
    CHECK(!decodes(zero)); // a session of 0
    bool threw = false;
    try { ProtocolCodec::encode(RejoinChallengeMessage{0, {}}); } catch (const std::length_error&) { threw = true; }
    CHECK(threw);
    RejoinProofMessage pr;
    CHECK(roundTrip(pr, out) && !std::get<RejoinProofMessage>(out).present); // none: one byte
    frame = ProtocolCodec::encode(pr);
    CHECK(frame.size() == 4 + 2);
    pr.present = true;
    pr.slot = 7;
    pr.proof = rejoinProof(randomRejoinToken(), ch.nonce, ch.session, 7);
    CHECK(roundTrip(pr, out) && std::get<RejoinProofMessage>(out).slot == 7 && std::get<RejoinProofMessage>(out).proof == pr.proof);
    frame = ProtocolCodec::encode(pr);
    body.assign(frame.begin() + 4, frame.end());
    CHECK(!decodes(std::vector<uint8_t>(body.begin(), body.end() - 1)));
    std::vector<uint8_t> bad = body;
    bad[2] = 8; // the driver
    CHECK(!decodes(bad));
    bad = body;
    bad[1] = 2; // the flag
    CHECK(!decodes(bad));
    pr.slot = 8;
    threw = false;
    try { ProtocolCodec::encode(pr); } catch (const std::length_error&) { threw = true; }
    CHECK(threw);
    CHECK(roundTrip(SessionEndMessage{}, out) && std::holds_alternative<SessionEndMessage>(out));
    frame = ProtocolCodec::encode(SessionEndMessage{});
    CHECK(frame.size() == 4 + 1);
    body.assign(frame.begin() + 4, frame.end());
    body.push_back(0);
    CHECK(!decodes(body));
    // JoinResult.refusal.
    JoinResultMessage jr{false, 3, "nein", RejoinRefusal::GivenToHost};
    CHECK(roundTrip(jr, out) && std::get<JoinResultMessage>(out).refusal == RejoinRefusal::GivenToHost);
    frame = ProtocolCodec::encode(jr);
    body.assign(frame.begin() + 4, frame.end());
    body.back() = uint8_t(RejoinRefusal::GivenToHost) + 1;
    CHECK(!decodes(body));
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
    // A new connection with this machine's Hello (`edition` changed: another rally.exe) and
    // a stored credential; the joiner's state when it settled.
    std::unique_ptr<LobbyClient> join(const std::optional<RejoinCredential>& key, bool edition = false) {
        std::string error;
        HelloMessage hello = mine;
        hello.name = "Bert";
        if (edition) hello.exeSha256[0] ^= 1;
        auto c = LobbyClient::join("127.0.0.1", hostNet->port(), hello, board, towns, error);
        CHECK(c != nullptr);
        if (!c) return c;
        if (key) c->setRejoinKey(*key);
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
    auto plain = l.join(std::nullopt);
    CHECK(plain && plain->state() == LobbyClient::State::Refused && plain->reason() == "Das Spiel hat begonnen.");
    RejoinCredential wrong = l.credential;
    wrong.token[0] ^= 1;
    auto w = l.join(wrong);
    CHECK(w && w->state() == LobbyClient::State::Refused && w->reason() == rejoinRefusalText(RejoinRefusal::WrongToken, false));
    RejoinCredential other = l.credential;
    other.session ^= 1; // another game that ran at this address
    auto o = l.join(other);
    CHECK(o && o->state() == LobbyClient::State::Refused && o->reason() == "Das Spiel hat begonnen.");
    auto e = l.join(l.credential, true);
    CHECK(e && e->state() == LobbyClient::State::Refused && e->reason().find("rally.exe") != std::string::npos);
    CHECK(l.host->paused() && l.host->rejoins() == 0 && l.rejoined.empty());
    const std::vector<std::string> notes = l.host->takeNotes();
    for (const std::string& n : notes) CHECK(n.find("..") == std::string::npos); // one full stop
    // His credential: the driver back.
    auto c = l.join(l.credential);
    CHECK(c && c->state() == LobbyClient::State::Started && c->lobby().rejoined && c->lobby().resumed);
    CHECK(!c->takeCredential()); // a rejoin gets no new credential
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
    CHECK(!session.sessionEnded());
    // A second connection with the same credential while he plays: refused.
    auto again = l.join(l.credential);
    CHECK(again && again->state() == LobbyClient::State::Refused
          && again->reason() == rejoinRefusalText(RejoinRefusal::StillConnected, false));
    // Lost again, given to the host: his credential is refused with the reason.
    c.reset();
    CHECK(l.pump([&] { return l.host->paused(); }));
    CHECK(l.host->giveToHost(1));
    auto late = l.join(l.credential);
    CHECK(late && late->state() == LobbyClient::State::Refused
          && late->reason() == rejoinRefusalText(RejoinRefusal::GivenToHost, false));
    CHECK(!l.host->paused() && l.host->rejoins() == 1);
}

// The host ends the game for good: its clients hear SessionEnd before the connection closes
// (the transport sends what is queued when it stops), a closed connection alone is no end.
void checkSessionEnd() {
    Loop l;
    NetClientSession session(*l.clientNet, 1, 1, l.board, l.towns);
    session.setMirror(&l.mirror);
    session.requestSnapshot();
    CHECK(l.pump([&] { return session.mirrored(); }, [&] { session.update(); }));
    l.host->endSession();
    l.host.reset();
    l.hostNet.reset(); // stops: the queued SessionEnd still goes out
    for (int i = 0; i < 2000 && !session.lost(); ++i) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(session.lost() && session.sessionEnded());
    if (!session.sessionEnded()) std::fprintf(stderr, "lost: %s\n", session.reason().c_str());
    Loop quiet; // a host that just closes
    NetClientSession other(*quiet.clientNet, 1, 1, quiet.board, quiet.towns);
    quiet.host.reset();
    quiet.hostNet.reset();
    for (int i = 0; i < 2000 && !other.lost(); ++i) {
        other.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(other.lost() && !other.sessionEnded());
}

// A false host that names the game's session (public in the LAN answer) and challenges the
// joiner: it gets an answer to its own nonce only, which the real host does not take for
// any other; the token never leaves. And the credential is taken once, only before the start.
void checkFalseHost() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    const HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Bert");
    RejoinTable real(0x5eed);
    const RejoinCredential key = *real.issue(2);
    real.lost(2);
    std::string error;
    auto fake = NetTransport::host("127.0.0.1", 0, NetOptions{}, error);
    CHECK(fake != nullptr);
    if (!fake) return;
    // Runs the false host until `want` messages came, each passed to `seen`.
    const auto serve = [&](LobbyClient& client, size_t want, const std::function<void(int, const Message&)>& seen,
                           std::vector<std::vector<uint8_t>>& bodies) {
        size_t got = 0;
        for (int i = 0; i < 3000 && got < want; ++i) {
            client.update();
            std::vector<NetEvent> ev;
            fake->poll(ev);
            for (const NetEvent& e : ev) {
                if (e.kind != NetEvent::Kind::Message) continue;
                bodies.push_back(e.body);
                Message m;
                std::string why;
                CHECK(ProtocolCodec::decode(e.body, board, towns, m, why));
                ++got;
                seen(e.peer, m);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return got;
    };
    const RejoinNonce nonce = randomRejoinNonce();
    std::vector<std::vector<uint8_t>> bodies;
    auto client = LobbyClient::join("127.0.0.1", fake->port(), mine, board, towns, error);
    CHECK(client != nullptr);
    if (!client) return;
    client->setRejoinKey(key);
    std::optional<RejoinProofMessage> proof;
    int clientPeer = -1;
    CHECK(serve(*client, 2, [&](int peer, const Message& m) {
        clientPeer = peer;
        if (std::holds_alternative<HelloMessage>(m)) fake->send(peer, ProtocolCodec::encode(RejoinChallengeMessage{key.session, nonce}));
        if (const auto* p = std::get_if<RejoinProofMessage>(&m)) proof = *p;
    }, bodies) == 2);
    CHECK(proof && proof->present && proof->slot == 2);
    for (const std::vector<uint8_t>& b : bodies) // the token is in nothing it sent
        CHECK(std::search(b.begin(), b.end(), key.token.begin(), key.token.end()) == b.end());
    if (proof) {
        CHECK(real.prove(2, randomRejoinNonce(), proof->proof).refusal == RejoinRefusal::WrongToken); // the real host's nonce
        CHECK(real.prove(2, nonce, proof->proof).accepted()); // only the false host's own nonce
    }
    // A second challenge on the same connection is not answered.
    fake->send(clientPeer, ProtocolCodec::encode(RejoinChallengeMessage{key.session, randomRejoinNonce()}));
    bodies.clear();
    CHECK(serve(*client, 1, [](int, const Message&) {}, bodies) == 0);
    client.reset();
    // A joiner without a credential: the first Credential after his acceptance is kept, a
    // second one and one after the start are not; one before the acceptance takes none.
    const auto joinFake = [&](const std::function<void(int)>& frames) {
        auto j = LobbyClient::join("127.0.0.1", fake->port(), mine, board, towns, error);
        CHECK(j != nullptr);
        if (!j) return j;
        std::vector<std::vector<uint8_t>> seen;
        serve(*j, 1, [&](int peer, const Message& m) { if (std::holds_alternative<HelloMessage>(m)) frames(peer); }, seen);
        for (int i = 0; i < 200; ++i) { // the rest of the frames
            j->update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return j;
    };
    const RejoinToken first = randomRejoinToken();
    auto joiner = joinFake([&](int peer) {
        fake->send(peer, ProtocolCodec::encode(JoinResultMessage{true, peer, {}}));
        fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x12, 1, first}));
        fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x13, 1, randomRejoinToken()})); // a second
    });
    std::optional<RejoinCredential> got = joiner ? joiner->takeCredential() : std::nullopt;
    CHECK(joiner && joiner->state() == LobbyClient::State::Joined && got && got->session == 0x12 && got->token == first);
    CHECK(joiner && !joiner->takeCredential());
    // A stored key of an earlier game at this address (a lobby sends no challenge): the new
    // game's credential is taken all the same.
    auto stale = LobbyClient::join("127.0.0.1", fake->port(), mine, board, towns, error);
    CHECK(stale != nullptr);
    if (stale) {
        stale->setRejoinKey(RejoinCredential{0x77, 1, randomRejoinToken()});
        std::vector<std::vector<uint8_t>> seen;
        serve(*stale, 1, [&](int peer, const Message& m) {
            if (!std::holds_alternative<HelloMessage>(m)) return;
            LobbyMessage started;
            started.you = peer;
            started.started = true;
            fake->send(peer, ProtocolCodec::encode(JoinResultMessage{true, peer, {}}));
            fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x78, 1, first}));
            fake->send(peer, ProtocolCodec::encode(started));
        }, seen);
        for (int i = 0; i < 200 && stale->state() != LobbyClient::State::Started; ++i) {
            stale->update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const std::optional<RejoinCredential> taken = stale->takeCredential();
        CHECK(stale->state() == LobbyClient::State::Started && taken && taken->session == 0x78);
    }
    auto early = joinFake([&](int peer) {
        fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x14, 1, randomRejoinToken()})); // not accepted yet
        fake->send(peer, ProtocolCodec::encode(JoinResultMessage{true, peer, {}}));
        fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x15, 1, randomRejoinToken()}));
    });
    CHECK(early && early->state() == LobbyClient::State::Joined && !early->takeCredential());
    auto late = joinFake([&](int peer) {
        LobbyMessage started;
        started.you = peer;
        started.started = true;
        fake->send(peer, ProtocolCodec::encode(JoinResultMessage{true, peer, {}}));
        fake->send(peer, ProtocolCodec::encode(started));
        fake->send(peer, ProtocolCodec::encode(CredentialMessage{0x16, 1, randomRejoinToken()})); // after the start
    });
    CHECK(late && late->state() == LobbyClient::State::Started && !late->takeCredential());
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
    if (got) {
        const RejoinNonce n = randomRejoinNonce();
        CHECK(host->rejoin().prove(1, n, rejoinProof(got->token, n, got->session, 1)).refusal == RejoinRefusal::StillConnected);
    }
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
    checkHmac();
    checkTable();
    checkStore();
    checkDefaultDirectory();
    std::vector<Town> towns;
    const Board board = ring(towns);
    checkFrames(board, towns);
    checkRetarget();
    checkLobbyCredential();
    checkLoopback();
    checkFalseHost();
    checkSessionEnd();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
