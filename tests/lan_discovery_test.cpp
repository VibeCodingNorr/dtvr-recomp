// SPDX-License-Identifier: GPL-3.0-only
// Tests of the LAN discovery (src/lan_discovery.hpp, recomp): the packets' round trip and
// refusal of malformed, oversized and foreign input; the mismatch and the row label; a
// loopback query and answer between a LanBrowser and a LobbyHost's responder, a started
// game no longer answering, a game dropping out after the stale time, the rate limit.
#include "lan_discovery.hpp"
#include "lobby.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

uint32_t now() {
    return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool wait(const std::function<bool()>& step, int ms = 3000) {
    const uint32_t end = now() + uint32_t(ms);
    while (int32_t(now() - end) < 0) {
        if (step()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return step();
}

void codecTests() {
    LanQuery q{0x12345678};
    const auto qb = lan_codec::encode(q);
    LanQuery q2;
    CHECK(qb.size() == 10 && lan_codec::decode(qb.data(), qb.size(), q2) && q2.nonce == 0x12345678);
    LanAnswer a;
    a.nonce = 7;
    a.protocol = kProtocolVersion;
    a.rules = 61;
    a.saveFormat = 8;
    a.exeSha256[0] = 0xAA;
    a.dataFingerprint = 0x0102030405060708ull;
    a.tcpPort = 41997;
    a.freeDrivers = 3;
    a.name = "Helmut Pöhl";
    a.version = "0.0.1";
    const auto ab = lan_codec::encode(a);
    LanAnswer a2;
    CHECK(lan_codec::decode(ab.data(), ab.size(), a2) && a2.name == a.name && a2.version == "0.0.1" && a2.tcpPort == 41997
          && a2.freeDrivers == 3 && a2.dataFingerprint == a.dataFingerprint && a2.exeSha256 == a.exeSha256 && a2.rules == 61);
    // A query is no answer and the other way round.
    CHECK(!lan_codec::decode(qb.data(), qb.size(), a2) && !lan_codec::decode(ab.data(), ab.size(), q2));
    // Every truncation and one byte more are refused.
    for (size_t n = 0; n < ab.size(); ++n) CHECK(!lan_codec::decode(ab.data(), n, a2));
    for (size_t n = 0; n < qb.size(); ++n) CHECK(!lan_codec::decode(qb.data(), n, q2));
    auto longer = ab;
    longer.push_back(0);
    CHECK(!lan_codec::decode(longer.data(), longer.size(), a2));
    auto qlonger = qb;
    qlonger.push_back(0);
    CHECK(!lan_codec::decode(qlonger.data(), qlonger.size(), q2));
    // Another magic, version or type; a zero port; too many drivers; bad UTF-8; long fields.
    for (size_t at : {0u, 3u, 4u, 5u}) {
        auto bad = ab;
        bad[at] ^= 0x40;
        CHECK(!lan_codec::decode(bad.data(), bad.size(), a2));
    }
    LanAnswer b = a;
    b.tcpPort = 0;
    auto bb = lan_codec::encode(b);
    CHECK(!lan_codec::decode(bb.data(), bb.size(), a2));
    b = a;
    b.freeDrivers = 9;
    bb = lan_codec::encode(b);
    CHECK(!lan_codec::decode(bb.data(), bb.size(), a2));
    b = a;
    b.name = std::string("\xC3\x28", 2);
    bb = lan_codec::encode(b);
    CHECK(!lan_codec::decode(bb.data(), bb.size(), a2));
    b = a;
    b.name.assign(200, 'x'); // encode cuts it to kMaxNameBytes
    bb = lan_codec::encode(b);
    CHECK(lan_codec::decode(bb.data(), bb.size(), a2) && a2.name.size() == kMaxNameBytes);
    auto lengths = ab; // a name length that does not fit the packet
    lengths[60] = uint8_t(lengths[60] + 1);
    CHECK(!lan_codec::decode(lengths.data(), lengths.size(), a2));
    std::vector<uint8_t> huge(kMaxPacketBytes + 1, 0);
    std::copy(ab.begin(), ab.end(), huge.begin());
    CHECK(!lan_codec::decode(huge.data(), huge.size(), a2));
    CHECK(!lan_codec::decode(nullptr, 10, q2));

    // The mismatch and the label.
    HelloMessage mine;
    mine.rules = 61;
    mine.saveFormat = 8;
    mine.exeSha256 = a.exeSha256;
    mine.dataFingerprint = a.dataFingerprint;
    CHECK(lanMismatch(mine, a, false).empty());
    LanAnswer other = a;
    other.exeSha256[0] = 0;
    CHECK(lanMismatch(mine, other, false) == "andere Ausgabe" && lanMismatch(mine, other, true) == "another edition");
    other = a;
    other.rules = 60;
    CHECK(lanMismatch(mine, other, false) == "andere Version");
    other = a;
    other.dataFingerprint = 1;
    CHECK(lanMismatch(mine, other, false) == "andere Spieldaten");
    LanGame g{"192.168.0.7", a, 0, {}};
    CHECK(g.label(false) == "Helmut Pöhl – 3 Fahrer frei – 192.168.0.7" && g.selectable());
    g.answer.tcpPort = 5000;
    g.answer.freeDrivers = 1;
    CHECK(g.label(true) == "Helmut Pöhl – 1 driver free – 192.168.0.7:5000");
    g.answer.freeDrivers = 0;
    CHECK(!g.selectable() && g.label(false).find("kein Fahrer frei") != std::string::npos);
    CHECK(lanPrintable(std::string("A\x01\nB\x7F\xC2\x85" "C\xC3\xB6") + "\t") == "ABC\xC3\xB6");
    g.answer.name = "Bo\rb\x1B[2J";
    CHECK(g.label(false).rfind("Bob[2J \u2013", 0) == 0); // no control character reaches the row
    g.answer.name = std::string("\x01\x02", 2);
    CHECK(g.label(true).rfind("(no name)", 0) == 0);
    g.answer.resumed = true;
    g.answer.freeDrivers = 1;
    CHECK(g.label(false).find("fortgesetztes Spiel, 1 Fahrer wartet") != std::string::npos);
    g.answer.freeDrivers = 2;
    CHECK(g.label(true).find("reopened game, 2 players awaited") != std::string::npos && g.selectable());
    auto resumedBytes = lan_codec::encode(g.answer);
    LanAnswer r2;
    CHECK(lan_codec::decode(resumedBytes.data(), resumedBytes.size(), r2) && r2.resumed);
    resumedBytes[59] = 2; // the flag is 0 or 1
    CHECK(!lan_codec::decode(resumedBytes.data(), resumedBytes.size(), r2));
    g.answer.resumed = false;
    g.mismatch = "andere Ausgabe";
    g.answer.freeDrivers = 2;
    CHECK(!g.selectable() && g.label(false).find("andere Ausgabe, nicht wählbar") != std::string::npos);
}

} // namespace

int main() {
    codecTests();

    // Loopback: a host's lobby answers a browser's query on a free UDP port.
    Board board;
    board.fields.resize(3);
    std::vector<Town> towns(1);
    towns[0].name = "London";
    std::array<std::string, kPlayerSlots> names;
    for (int s = 0; s < kPlayerSlots; ++s) names[size_t(s)] = "Fahrer" + std::to_string(s);
    const HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Gastgeber");
    std::string error;
    auto host = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
    CHECK(host != nullptr);
    if (!host) return 1;
    auto probe = LanResponder::open(0, error, "127.0.0.1"); // a free port for the test
    CHECK(probe != nullptr);
    const uint16_t udp = probe ? probe->port() : 0;
    probe.reset();
    CHECK(host->startDiscovery(udp, "0.0.1", error, "127.0.0.1"));
    host->setHostName("Helmut");
    auto browser = LanBrowser::open(mine, false, error, udp, {"127.0.0.1"});
    CHECK(browser != nullptr);
    if (!browser) return 1;
    CHECK(wait([&] {
        host->update(now());
        browser->update(now());
        return !browser->games().empty();
    }));
    auto games = browser->games();
    CHECK(games.size() == 1 && games[0].address == "127.0.0.1" && games[0].answer.tcpPort == host->port()
          && games[0].answer.name == "Helmut" && games[0].answer.version == "0.0.1" && games[0].mismatch.empty()
          && games[0].answer.freeDrivers == 6 && games[0].selectable()); // P0 human, P1 computer, 6 open
    CHECK(games[0].label(false) == "Helmut – 6 Fahrer frei – 127.0.0.1:" + std::to_string(host->port()));

    // Another edition's browser sees the game but cannot join it.
    const HelloMessage english = ProtocolCodec::hello(board, towns, Edition::EnglishRetail, "x");
    auto other = LanBrowser::open(english, true, error, udp, {"127.0.0.1"});
    CHECK(other && wait([&] {
        host->update(now());
        other->update(now());
        return !other->games().empty();
    }));
    CHECK(other && other->games()[0].mismatch == "another edition" && !other->games()[0].selectable());

    // A foreign datagram to the responder and to the browser is ignored.
    {
        const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(udp);
        ::inet_pton(AF_INET, "127.0.0.1", &to.sin_addr);
        const char junk[] = "GET / HTTP/1.0\r\n\r\n";
        ::sendto(fd, junk, sizeof junk, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
        ::close(fd);
        host->update(now());
    }

    // A started game no longer answers; the browser drops it after the stale time.
    CHECK(host->setSlot(1, LobbySlotKind::Computer) && host->start());
    const uint32_t started = now();
    browser->update(started);
    CHECK(!browser->games().empty()); // still within the stale time
    browser->update(started + LanBrowser::kStaleMs + 1);
    host->update(now());
    CHECK(browser->games().empty());
    CHECK(browser->searched());

    // The rate limit: a responder answers at most kMaxAnswersPerSecond queries a second.
    auto responder = LanResponder::open(0, error, "127.0.0.1");
    CHECK(responder != nullptr);
    if (responder) {
        const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(responder->port());
        ::inet_pton(AF_INET, "127.0.0.1", &to.sin_addr);
        sockaddr_in self{};
        self.sin_family = AF_INET;
        ::inet_pton(AF_INET, "127.0.0.1", &self.sin_addr);
        ::bind(fd, reinterpret_cast<const sockaddr*>(&self), sizeof self);
        const auto packet = lan_codec::encode(LanQuery{1});
        for (int i = 0; i < 50; ++i)
            ::sendto(fd, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        LanAnswer answer = host->discoveryAnswer();
        responder->update(answer, 1000);
        responder->update(answer, 1001);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        int answers = 0;
        uint8_t buffer[512];
        while (::recv(fd, buffer, sizeof buffer, 0) > 0) ++answers;
        ::close(fd);
        CHECK(answers == LanResponder::kMaxAnswersPerSecond);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
