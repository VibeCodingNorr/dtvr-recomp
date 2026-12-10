// SPDX-License-Identifier: GPL-3.0-only
#include "lan_discovery.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <random>
#include <tuple>

namespace dtvr {

namespace {

constexpr uint8_t kMagic[4] = {'D', 'T', 'V', 'L'};
enum : uint8_t { kQuery = 1, kAnswer = 2 };
constexpr size_t kHeader = 6;           // magic, version, type
constexpr size_t kQueryBytes = kHeader + 4;
constexpr size_t kAnswerFixed = kHeader + 4 + 2 * 3 + 32 + 8 + 2 + 1 + 1 + 8 + 1 + 1; // + name + version
constexpr int kPacketsPerUpdate = 64;   // bounded work per frame

void header(std::vector<uint8_t>& out, uint8_t type) {
    out.insert(out.end(), kMagic, kMagic + 4);
    out.push_back(kDiscoveryVersion);
    out.push_back(type);
}
void put16(std::vector<uint8_t>& out, uint16_t v) { out.push_back(uint8_t(v)); out.push_back(uint8_t(v >> 8)); }
void put32(std::vector<uint8_t>& out, uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); }
void put64(std::vector<uint8_t>& out, uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back(uint8_t(v >> (8 * i))); }

struct Reader {
    const uint8_t* p;
    size_t left;
    bool ok = true;
    bool take(size_t n) { if (!ok || left < n) { ok = false; return false; } return true; }
    uint8_t u8() { if (!take(1)) return 0; const uint8_t v = *p; ++p; --left; return v; }
    uint16_t u16() { const uint16_t a = u8(); return uint16_t(a | (u8() << 8)); }
    uint32_t u32() { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= uint32_t(u8()) << (8 * i); return v; }
    uint64_t u64() { uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= uint64_t(u8()) << (8 * i); return v; }
    std::string text(size_t n) {
        if (!take(n)) return {};
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        left -= n;
        return s;
    }
};

bool readHeader(Reader& r, uint8_t type) {
    for (uint8_t m : kMagic)
        if (r.u8() != m) return false;
    return r.u8() == kDiscoveryVersion && r.u8() == type && r.ok;
}

std::string numeric(const sockaddr_in& a) {
    char text[INET_ADDRSTRLEN] = {};
    ::inet_ntop(AF_INET, &a.sin_addr, text, sizeof text);
    return text;
}

} // namespace

// A non-blocking IPv4 UDP socket (RAII).
class UdpSocket {
public:
    explicit UdpSocket(int fd) : fd_(fd) {}
    ~UdpSocket() { if (fd_ >= 0) ::close(fd_); }
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    int fd() const { return fd_; }

    static std::unique_ptr<UdpSocket> open(const std::string& address, uint16_t port, bool broadcast, std::string& error) {
        const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) { error = std::string("socket: ") + std::strerror(errno); return nullptr; }
        auto s = std::make_unique<UdpSocket>(fd);
        const int one = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#ifdef SO_REUSEPORT
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one); // several hosts on one machine
#endif
        if (broadcast) ::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (!address.empty() && ::inet_pton(AF_INET, address.c_str(), &a.sin_addr) != 1) {
            error = "keine IPv4-Adresse: " + address;
            return nullptr;
        }
        if (::bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
            error = "UDP-Port " + std::to_string(port) + ": " + std::strerror(errno);
            return nullptr;
        }
        return s;
    }
    uint16_t boundPort() const {
        sockaddr_in a{};
        socklen_t len = sizeof a;
        if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &len) != 0) return 0;
        return ntohs(a.sin_port);
    }
    // One datagram, or false when none waits. Larger datagrams are cut and then refused.
    bool receive(std::vector<uint8_t>& data, sockaddr_in& from) {
        data.resize(kMaxPacketBytes + 1);
        socklen_t len = sizeof from;
        const ssize_t n = ::recvfrom(fd_, data.data(), data.size(), MSG_TRUNC, reinterpret_cast<sockaddr*>(&from), &len);
        if (n < 0) return false;
        data.resize(size_t(n) > data.size() ? data.size() : size_t(n)); // MSG_TRUNC: the real size
        if (size_t(n) > kMaxPacketBytes) data.assign(kMaxPacketBytes + 1, 0); // oversized: refused by decode
        return true;
    }
    void send(const std::vector<uint8_t>& data, const sockaddr_in& to) {
        ::sendto(fd_, data.data(), data.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }

private:
    int fd_;
};

namespace lan_codec {

std::vector<uint8_t> encode(const LanQuery& query) {
    std::vector<uint8_t> out;
    header(out, kQuery);
    put32(out, query.nonce);
    return out;
}

std::vector<uint8_t> encode(const LanAnswer& a) {
    std::vector<uint8_t> out;
    header(out, kAnswer);
    put32(out, a.nonce);
    put16(out, a.protocol);
    put16(out, a.rules);
    put16(out, a.saveFormat);
    out.insert(out.end(), a.exeSha256.begin(), a.exeSha256.end());
    put64(out, a.dataFingerprint);
    put16(out, a.tcpPort);
    out.push_back(a.freeDrivers);
    out.push_back(a.running ? 2 : a.resumed ? 1 : 0); // format version 3: 2 a running game
    put64(out, a.running ? a.session : 0);
    const std::string name = a.name.substr(0, kMaxNameBytes);
    const std::string version = a.version.substr(0, kMaxVersionBytes);
    out.push_back(uint8_t(name.size()));
    out.push_back(uint8_t(version.size()));
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), version.begin(), version.end());
    return out;
}

bool decode(const uint8_t* data, size_t size, LanQuery& query) {
    if (!data || size != kQueryBytes) return false;
    Reader r{data, size};
    if (!readHeader(r, kQuery)) return false;
    query.nonce = r.u32();
    return r.ok && r.left == 0;
}

bool decode(const uint8_t* data, size_t size, LanAnswer& a) {
    if (!data || size < kAnswerFixed || size > kMaxPacketBytes) return false;
    Reader r{data, size};
    if (!readHeader(r, kAnswer)) return false;
    LanAnswer out;
    out.nonce = r.u32();
    out.protocol = r.u16();
    out.rules = r.u16();
    out.saveFormat = r.u16();
    for (uint8_t& b : out.exeSha256) b = r.u8();
    out.dataFingerprint = r.u64();
    out.tcpPort = r.u16();
    out.freeDrivers = r.u8();
    const uint8_t state = r.u8();
    if (state > 2) return false;
    out.resumed = state == 1;
    out.running = state == 2;
    out.session = r.u64();
    if (out.running != (out.session != 0)) return false; // only a running game names its session
    const size_t nameBytes = r.u8(), versionBytes = r.u8();
    if (!r.ok || nameBytes > kMaxNameBytes || versionBytes > kMaxVersionBytes || r.left != nameBytes + versionBytes)
        return false;
    out.name = r.text(nameBytes);
    out.version = r.text(versionBytes);
    if (!r.ok || r.left != 0 || out.tcpPort == 0 || out.freeDrivers > kPlayerSlots) return false;
    if (!validUtf8(out.name) || !validUtf8(out.version)) return false;
    a = std::move(out);
    return true;
}

} // namespace lan_codec

std::string lanMismatch(const HelloMessage& mine, const LanAnswer& t, bool english) {
    if (t.protocol != mine.protocol || t.rules != mine.rules || t.saveFormat != mine.saveFormat)
        return english ? "another version" : "andere Version";
    if (t.exeSha256 != mine.exeSha256) return english ? "another edition" : "andere Ausgabe";
    if (t.dataFingerprint != mine.dataFingerprint) return english ? "other game data" : "andere Spieldaten";
    return {};
}

// A host's text without control characters (C0, DEL and the C1 range U+0080-U+009F, which
// UTF-8 writes as C2 80 .. C2 9F): nothing of another machine moves the dialog's text.
std::string lanPrintable(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x20 || c == 0x7F) continue;
        if (c == 0xC2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) >= 0x80
            && static_cast<unsigned char>(text[i + 1]) <= 0x9F) {
            ++i;
            continue;
        }
        out += char(c);
    }
    return out;
}

std::string LanGame::label(bool english) const {
    const std::string name = lanPrintable(answer.name);
    const std::string who = name.empty() ? (english ? "(no name)" : "(ohne Name)") : name;
    std::string where = address;
    if (answer.tcpPort != kDefaultPort) where += ":" + std::to_string(answer.tcpPort);
    std::string state;
    if (!mismatch.empty()) state = mismatch + (english ? ", cannot be joined" : ", nicht wählbar");
    else if (answer.running) // recomp (format version 3): a running game whose drivers lost their connection
        state = (english ? "running game, " : "laufendes Spiel, ") + std::to_string(answer.freeDrivers)
                + (english ? (answer.freeDrivers == 1 ? " driver missing" : " drivers missing")
                           : (answer.freeDrivers == 1 ? " Fahrer fehlt" : " Fahrer fehlen"));
    else if (answer.resumed)
        state = (english ? "reopened game, " : "fortgesetztes Spiel, ") + std::to_string(answer.freeDrivers)
                + (english ? (answer.freeDrivers == 1 ? " player awaited" : " players awaited")
                           : (answer.freeDrivers == 1 ? " Fahrer wartet" : " Fahrer warten"));
    else if (answer.freeDrivers == 0) state = english ? "no driver free" : "kein Fahrer frei";
    else if (answer.freeDrivers == 1) state = english ? "1 driver free" : "1 Fahrer frei";
    else state = std::to_string(answer.freeDrivers) + (english ? " drivers free" : " Fahrer frei");
    return who + " – " + state + " – " + where;
}

std::unique_ptr<LanResponder> LanResponder::open(uint16_t port, std::string& error, const std::string& address) {
    auto socket = UdpSocket::open(address, port, false, error);
    if (!socket) return nullptr;
    const uint16_t bound = socket->boundPort();
    return std::unique_ptr<LanResponder>(new LanResponder(std::move(socket), bound));
}

LanResponder::LanResponder(std::unique_ptr<UdpSocket> socket, uint16_t port) : socket_(std::move(socket)), port_(port) {}
LanResponder::~LanResponder() = default;

void LanResponder::update(const LanAnswer& answer, uint32_t nowMs, bool reply) {
    if (nowMs - windowStart_ >= 1000) { windowStart_ = nowMs; answered_ = 0; }
    std::vector<uint8_t> data;
    sockaddr_in from{};
    for (int i = 0; i < kPacketsPerUpdate && socket_->receive(data, from); ++i) {
        LanQuery q;
        if (!lan_codec::decode(data.data(), data.size(), q) || from.sin_port == 0 || !reply) continue;
        if (answered_ >= kMaxAnswersPerSecond) continue;
        ++answered_;
        LanAnswer a = answer;
        a.nonce = q.nonce;
        socket_->send(lan_codec::encode(a), from);
    }
}

std::unique_ptr<LanBrowser> LanBrowser::open(const HelloMessage& mine, bool english, std::string& error, uint16_t port,
                                             std::vector<std::string> targets) {
    auto socket = UdpSocket::open("", 0, true, error);
    if (!socket) return nullptr;
    return std::unique_ptr<LanBrowser>(new LanBrowser(std::move(socket), mine, english, port, std::move(targets)));
}

LanBrowser::LanBrowser(std::unique_ptr<UdpSocket> socket, const HelloMessage& mine, bool english, uint16_t port,
                       std::vector<std::string> targets)
    : socket_(std::move(socket)), mine_(mine), english_(english), port_(port), targets_(std::move(targets)) {
    std::random_device seed;
    nonce_ = seed();
}

LanBrowser::~LanBrowser() = default;

void LanBrowser::query(uint32_t nowMs) {
    std::vector<std::string> targets = targets_;
    if (targets.empty()) { // the limited broadcast, every interface's broadcast, this machine
        targets = {"255.255.255.255", "127.0.0.1"};
        ifaddrs* list = nullptr;
        if (::getifaddrs(&list) == 0) {
            for (ifaddrs* i = list; i; i = i->ifa_next)
                if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_BROADCAST)
                    && (i->ifa_flags & IFF_UP) && i->ifa_broadaddr)
                    targets.push_back(numeric(*reinterpret_cast<const sockaddr_in*>(i->ifa_broadaddr)));
            ::freeifaddrs(list);
        }
        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    }
    ++nonce_;
    const std::vector<uint8_t> packet = lan_codec::encode(LanQuery{nonce_});
    for (const std::string& t : targets) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(port_);
        if (::inet_pton(AF_INET, t.c_str(), &to.sin_addr) == 1) socket_->send(packet, to);
    }
    lastQuery_ = nowMs;
    if (!queried_) firstQuery_ = nowMs;
    queried_ = true;
}

void LanBrowser::update(uint32_t nowMs) {
    if (!queried_ || nowMs - lastQuery_ >= kQueryMs) query(nowMs);
    std::vector<uint8_t> data;
    sockaddr_in from{};
    for (int i = 0; i < kPacketsPerUpdate && socket_->receive(data, from); ++i) {
        LanAnswer a;
        // Only answers to this browser's last two queries (a slow answer of the round before).
        if (!lan_codec::decode(data.data(), data.size(), a) || (a.nonce != nonce_ && a.nonce != nonce_ - 1)) continue;
        const std::string address = numeric(from);
        auto it = std::find_if(games_.begin(), games_.end(), [&](const LanGame& g) {
            return g.address == address && g.answer.tcpPort == a.tcpPort;
        });
        if (it == games_.end()) {
            if (games_.size() >= 64) continue; // bounded
            games_.push_back({});
            it = games_.end() - 1;
            it->address = address;
        }
        it->answer = std::move(a);
        it->seenMs = nowMs;
        it->mismatch = lanMismatch(mine_, it->answer, english_);
    }
    games_.erase(std::remove_if(games_.begin(), games_.end(), [&](const LanGame& g) { return nowMs - g.seenMs > kStaleMs; }),
                 games_.end());
    if (queried_ && nowMs - firstQuery_ >= kRoundMs) searched_ = true;
}

std::vector<LanGame> LanBrowser::games(size_t limit) const {
    std::vector<LanGame> out = games_;
    std::sort(out.begin(), out.end(), [](const LanGame& a, const LanGame& b) {
        return std::make_tuple(!a.selectable(), a.answer.name, a.address, a.answer.tcpPort)
               < std::make_tuple(!b.selectable(), b.answer.name, b.address, b.answer.tcpPort);
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

} // namespace dtvr
