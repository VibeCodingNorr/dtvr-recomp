// SPDX-License-Identifier: GPL-3.0-only
// Loopback tests of the TCP transport (src/net_transport.hpp, stage B2): two endpoints in
// one process; messages in order, a large frame, partial frames of a raw socket,
// duplicates handed on, a bad length, the idle timeout against a silent peer while the
// keepalive holds a quiet one, aborts on both sides, a refused connect, numeric
// addresses only, the peer limit and IPv6 where available.
#include "net_transport.hpp"
#include "protocol.hpp"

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

// Polls `t` into `events` until `done` holds or `ms` pass.
bool waitFor(NetTransport& t, std::vector<NetEvent>& events, const std::function<bool()>& done, int ms = 3000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        t.poll(events);
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    t.poll(events);
    return done();
}

int count(const std::vector<NetEvent>& events, NetEvent::Kind kind) {
    int n = 0;
    for (const NetEvent& e : events) n += e.kind == kind;
    return n;
}

std::vector<uint8_t> request(uint64_t revision) { return ProtocolCodec::encode(SnapshotRequestMessage{revision}); }

uint64_t revisionOf(const NetEvent& e) {
    Message m;
    std::string error;
    const std::vector<Town> none;
    const Board noBoard;
    return ProtocolCodec::decode(e.body, noBoard, none, m, error) ? std::get<SnapshotRequestMessage>(m).lastRevision : ~0ull;
}

// A plain POSIX client socket to the host (blocking).
int rawConnect(uint16_t port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { ::close(fd); return -1; }
    return fd;
}

} // namespace

int main() {
    NetOptions options;
    options.keepaliveMs = 100;
    options.idleTimeoutMs = 600;
    std::string error;
    CHECK(kDefaultPort == 41997);

    // Host and client: connect, messages both ways in order, a large frame.
    {
        auto host = NetTransport::host("127.0.0.1", 0, options, error);
        CHECK(host && host->isHost() && host->port() != 0);
        if (!host) return 1;
        auto client = NetTransport::connect("127.0.0.1", host->port(), options, error);
        CHECK(client && !client->isHost());
        std::vector<NetEvent> he, ce;
        CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Connected) == 1; }));
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        const int peer = he.empty() ? -1 : he[0].peer;
        CHECK(peer == 1 && ce[0].peer == 0);
        CHECK(!client->send(5, request(1)) && !client->send(0, {1, 2, 3}) && !client->send(0, {1, 0, 0, 0, 0}));
        for (uint64_t k = 0; k < 500; ++k) CHECK(client->send(0, request(k)));
        he.clear();
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Message) == 500; }));
        bool ordered = true;
        for (size_t k = 0; k < he.size(); ++k) ordered = ordered && revisionOf(he[k]) == k && he[k].peer == peer;
        CHECK(ordered);
        NoticesMessage big;
        Notice n;
        n.args.resize(8);
        for (NoticeArg& a : n.args) a.text = std::string(250, 'x');
        big.notices.assign(100, n); // about 200 KB
        const std::vector<uint8_t> frame = ProtocolCodec::encode(big);
        CHECK(frame.size() > 150000 && host->send(peer, frame) && host->send(peer, frame)); // a duplicate too
        ce.clear();
        CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Message) == 2; }));
        CHECK(ce.size() == 2 && ce[0].body.size() + 4 == frame.size() && ce[0].body == ce[1].body); // handed on twice
        // Quiet for longer than the idle timeout: the keepalive holds the connection.
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        he.clear();
        ce.clear();
        host->poll(he);
        client->poll(ce);
        CHECK(count(he, NetEvent::Kind::Disconnected) == 0 && count(ce, NetEvent::Kind::Disconnected) == 0);
        CHECK(count(he, NetEvent::Kind::Message) == 0); // keepalives are not handed out
        // The client ends: the host sees it go.
        client.reset();
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }));
        CHECK(!host->send(peer, request(1)));
    }
    // The host ends: the client sees it go. A local disconnect is reported too.
    {
        auto host = NetTransport::host("127.0.0.1", 0, options, error);
        auto client = NetTransport::connect("127.0.0.1", host->port(), options, error);
        std::vector<NetEvent> he, ce;
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Connected) == 1; }));
        host.reset();
        CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Disconnected) == 1; }));
        auto host2 = NetTransport::host("127.0.0.1", 0, options, error);
        auto client2 = NetTransport::connect("127.0.0.1", host2->port(), options, error);
        he.clear();
        CHECK(waitFor(*host2, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        host2->disconnect(he[0].peer);
        CHECK(waitFor(*host2, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }));
        ce.clear();
        CHECK(waitFor(*client2, ce, [&] { return count(ce, NetEvent::Kind::Disconnected) == 1; }));
    }
    // A raw socket: a frame in pieces, then a bad length; a silent one times out.
    {
        auto host = NetTransport::host("127.0.0.1", 0, options, error);
        const int fd = rawConnect(host->port());
        CHECK(fd >= 0);
        std::vector<NetEvent> he;
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        const std::vector<uint8_t> frame = request(42);
        for (uint8_t b : frame) {
            CHECK(::send(fd, &b, 1, MSG_NOSIGNAL) == 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Message) == 1; }));
        CHECK(revisionOf(he.back()) == 42);
        const uint8_t bad[4] = {0xFF, 0xFF, 0xFF, 0x7F}; // far above the limit
        CHECK(::send(fd, bad, 4, MSG_NOSIGNAL) == 4);
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Error) == 1; }));
        ::close(fd);
        const int silent = rawConnect(host->port());
        he.clear();
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }, 3000));
        ::close(silent);
    }
    // A flooding peer whose messages are not taken: disconnected at the bound of unpolled
    // messages, the host's queue stays bounded.
    {
        NetOptions small = options;
        small.maxPendingFrames = 100;
        auto host = NetTransport::host("127.0.0.1", 0, small, error);
        const int fd = rawConnect(host->port());
        const std::vector<uint8_t> frame = request(7);
        std::vector<uint8_t> flood;
        for (int k = 0; k < 1000; ++k) flood.insert(flood.end(), frame.begin(), frame.end());
        CHECK(::send(fd, flood.data(), flood.size(), MSG_NOSIGNAL) == ssize_t(flood.size()));
        std::this_thread::sleep_for(std::chrono::milliseconds(300)); // the host does not poll meanwhile
        std::vector<NetEvent> he;
        host->poll(he);
        CHECK(count(he, NetEvent::Kind::Message) <= 101 && count(he, NetEvent::Kind::Disconnected) == 1);
        ::close(fd);
    }
    // Slow senders: a frame trickled byte by byte (each byte keeps the connection fresh)
    // ends at the frame deadline; keepalives alone end at the first-message deadline.
    {
        NetOptions slow = options;
        slow.frameDeadlineMs = 300;
        slow.firstMessageMs = 500;
        slow.idleTimeoutMs = 5000;
        auto host = NetTransport::host("127.0.0.1", 0, slow, error);
        const int trickle = rawConnect(host->port());
        std::vector<NetEvent> he;
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        const std::vector<uint8_t> frame = request(9);
        bool cut = false;
        for (size_t k = 0; k < frame.size() - 1 && !cut; ++k) { // never the last byte
            ::send(trickle, &frame[k], 1, MSG_NOSIGNAL);
            cut = waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }, 100);
        }
        CHECK(cut && count(he, NetEvent::Kind::Message) == 0);
        ::close(trickle);
        const int quiet = rawConnect(host->port());
        he.clear();
        CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        const uint8_t keepalive[5] = {1, 0, 0, 0, 0};
        bool ended = false;
        for (int k = 0; k < 20 && !ended; ++k) {
            ::send(quiet, keepalive, 5, MSG_NOSIGNAL);
            ended = waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }, 100);
        }
        CHECK(ended);
        ::close(quiet);
        // At most maxPerAddress connections from one address.
        NetOptions two = options;
        two.maxPerAddress = 2;
        auto limited = NetTransport::host("127.0.0.1", 0, two, error);
        const int a = rawConnect(limited->port()), b = rawConnect(limited->port()), c = rawConnect(limited->port());
        he.clear();
        waitFor(*limited, he, [&] { return false; }, 300);
        CHECK(count(he, NetEvent::Kind::Connected) == 2);
        for (int fd : {a, b, c}) ::close(fd);
    }
    // The peer limit: connections above it are closed at once.
    {
        NetOptions two = options;
        two.maxPeers = 2;
        auto host = NetTransport::host("127.0.0.1", 0, two, error);
        std::vector<std::unique_ptr<NetTransport>> clients;
        for (int k = 0; k < 3; ++k) clients.push_back(NetTransport::connect("127.0.0.1", host->port(), options, error));
        std::vector<NetEvent> he;
        waitFor(*host, he, [&] { return false; }, 400);
        CHECK(count(he, NetEvent::Kind::Connected) == 2);
        int gone = 0;
        for (auto& c : clients) {
            std::vector<NetEvent> ce;
            waitFor(*c, ce, [&] { return count(ce, NetEvent::Kind::Disconnected) + count(ce, NetEvent::Kind::Error) > 0; }, 500);
            gone += count(ce, NetEvent::Kind::Disconnected) + count(ce, NetEvent::Kind::Error);
        }
        CHECK(gone == 1);
    }
    // A refused connect, names refused (no lookup), IPv6 loopback where it exists.
    {
        auto probe = NetTransport::host("127.0.0.1", 0, options, error);
        const uint16_t closed = probe->port();
        probe.reset(); // nothing listens there now
        auto client = NetTransport::connect("127.0.0.1", closed, options, error);
        std::vector<NetEvent> ce;
        CHECK(client && waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Error) == 1; }));
        CHECK(!NetTransport::connect("localhost", 1234, options, error) && !error.empty());
        CHECK(!NetTransport::connect("", 1234, options, error));
        CHECK(!NetTransport::host("300.1.2.3", 0, options, error));
        std::string v6error;
        auto host6 = NetTransport::host("::1", 0, options, v6error);
        if (host6) {
            auto c6 = NetTransport::connect("::1", host6->port(), options, error);
            std::vector<NetEvent> he;
            CHECK(waitFor(*host6, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        } else {
            std::printf("IPv6 loopback not available: %s\n", v6error.c_str());
        }
        auto any = NetTransport::host("", 0, options, error); // every address
        CHECK(any != nullptr);
        if (any) {
            auto c4 = NetTransport::connect("127.0.0.1", any->port(), options, error);
            std::vector<NetEvent> he;
            CHECK(waitFor(*any, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
        }
    }

    // Round mp-net-rejoin: frames that come with the other side's end (data and FIN in one
    // read) are handed on before the Disconnected; a transport that stops still sends what
    // was queued and ends with FIN (the client hears it all).
    {
        auto host = NetTransport::host("127.0.0.1", 0, options, error);
        CHECK(host != nullptr);
        if (host) {
            for (int round = 0; round < 20; ++round) {
                const int fd = rawConnect(host->port());
                CHECK(fd >= 0);
                std::vector<uint8_t> both = request(7);
                const std::vector<uint8_t> second = request(8);
                both.insert(both.end(), second.begin(), second.end());
                CHECK(::send(fd, both.data(), both.size(), MSG_NOSIGNAL) == ssize_t(both.size()));
                ::close(fd); // at once: the data and the FIN together
                std::vector<NetEvent> he;
                CHECK(waitFor(*host, he, [&] { return count(he, NetEvent::Kind::Disconnected) == 1; }));
                CHECK(count(he, NetEvent::Kind::Message) == 2);
                CHECK(he.size() == 4 && he[1].kind == NetEvent::Kind::Message && revisionOf(he[2]) == 8
                      && he[3].kind == NetEvent::Kind::Disconnected);
            }
        }
        for (int round = 0; round < 10; ++round) {
            auto h = NetTransport::host("127.0.0.1", 0, options, error);
            CHECK(h != nullptr);
            if (!h) break;
            auto client = NetTransport::connect("127.0.0.1", h->port(), options, error);
            std::vector<NetEvent> he, ce;
            CHECK(waitFor(*h, he, [&] { return count(he, NetEvent::Kind::Connected) == 1; }));
            CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Connected) == 1; }));
            CHECK(client->send(0, request(1))); // unread at the host when it stops
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            CHECK(h->send(he[0].peer, request(42)));
            h.reset();
            ce.clear();
            CHECK(waitFor(*client, ce, [&] { return count(ce, NetEvent::Kind::Disconnected) == 1; }));
            CHECK(count(ce, NetEvent::Kind::Message) == 1 && !ce.empty() && revisionOf(ce[0]) == 42);
        }
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
