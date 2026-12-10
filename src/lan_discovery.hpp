// SPDX-License-Identifier: GPL-3.0-only
// LAN discovery of open network games (no SDL; POSIX UDP sockets). RECOMP ADDITION, not in
// rally.exe (user decision 2026-12-02; docs/architecture.md "LAN game browser"). Separate
// from the TCP session protocol (src/protocol.hpp): a joiner's LanBrowser sends a small
// Query by IPv4 broadcast (255.255.255.255 and each interface's broadcast address, and
// 127.0.0.1 for a host on the same machine) to the discovery port kDiscoveryPort/UDP; every
// LanResponder of a host whose lobby is open and whose game has not started answers the
// sender with an Answer (host name, program version, protocol / rules / save format, the
// edition's rally.exe hash, the game data fingerprint, free drivers, the TCP port). IPv6
// (link-local multicast) is not done: the manual address field takes IPv6 addresses.
//
// Packets: magic "DTVL", format version, type, then fixed fields; a packet of another
// length, magic, version or type, an oversized one (more than kMaxPacketBytes) or a name
// that is no valid UTF-8 is ignored. The sockets are non-blocking and polled from the
// frame loop (a bounded number of packets per call), so nothing waits for the network.
// A responder answers at most kMaxAnswersPerSecond queries (no amplifier for floods).
#pragma once

#include "net_transport.hpp"
#include "protocol.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dtvr {

// Not an original value: the recomp's discovery port (UDP, the number of the game port).
constexpr uint16_t kDiscoveryPort = 41997;
constexpr size_t kMaxPacketBytes = 256;
constexpr size_t kMaxVersionBytes = 16;
constexpr uint8_t kDiscoveryVersion = 3; // 2: LanAnswer::resumed, 3: running, session

struct LanQuery {
    uint32_t nonce = 0; // echoed by the answer (answers to another query are dropped)
};
struct LanAnswer {
    uint32_t nonce = 0;
    uint16_t protocol = 0, rules = 0, saveFormat = 0;
    std::array<uint8_t, 32> exeSha256{};
    uint64_t dataFingerprint = 0;
    uint16_t tcpPort = 0;
    uint8_t freeDrivers = 0; // the lobby's open driver slots (a reopened game: its waiting ones)
    bool resumed = false;    // a saved network game reopened (format version 2)
    // Format version 3 (recomp, rejoin.hpp): a running game whose network players lost their
    // connection (freeDrivers: those drivers) and its session (the joiner's stored credential).
    bool running = false;
    uint64_t session = 0; // only for a running game, never 0 then
    std::string name;        // the host's name, UTF-8, at most kMaxNameBytes
    std::string version;     // the program version (VERSION), at most kMaxVersionBytes
};

namespace lan_codec {
std::vector<uint8_t> encode(const LanQuery& query);
std::vector<uint8_t> encode(const LanAnswer& answer);
// One of the two, or nothing for a packet that is not exactly a valid one.
bool decode(const uint8_t* data, size_t size, LanQuery& query);
bool decode(const uint8_t* data, size_t size, LanAnswer& answer);
} // namespace lan_codec

// A game found on the network.
struct LanGame {
    std::string address; // the answer's sender (numeric)
    LanAnswer answer;
    uint32_t seenMs = 0;
    std::string mismatch; // why it cannot be joined (empty: it can), German or English
    // "Helmut Pohl – 3 Fahrer frei – 192.168.0.7" (the port when it is not 41997), with the
    // mismatch instead of the free drivers.
    std::string label(bool english) const;
    bool selectable() const { return mismatch.empty() && answer.freeDrivers > 0; }
};

// `text` without control characters (C0, DEL, C1): a host's name in a label.
std::string lanPrintable(const std::string& text);

// Why `theirs` cannot join `mine` in the order of ProtocolCodec::mismatch; empty when it can.
std::string lanMismatch(const HelloMessage& mine, const LanAnswer& theirs, bool english);

class UdpSocket;

// The host's side: bound to the discovery port, answering while the lobby wants it.
class LanResponder {
public:
    // `address` "" for every IPv4 address; null with `error` when the port cannot be bound.
    static std::unique_ptr<LanResponder> open(uint16_t port, std::string& error, const std::string& address = "");
    ~LanResponder();
    // Answers the queries received since the last call with `answer` (nonce set per query);
    // `reply` false: reads them without an answer (a running game nobody can rejoin).
    void update(const LanAnswer& answer, uint32_t nowMs, bool reply = true);
    uint16_t port() const { return port_; }
    static constexpr int kMaxAnswersPerSecond = 32;

private:
    LanResponder(std::unique_ptr<UdpSocket> socket, uint16_t port);
    std::unique_ptr<UdpSocket> socket_;
    uint16_t port_;
    uint32_t windowStart_ = 0;
    int answered_ = 0;
};

// The joiner's side: queries every kQueryMs, collects answers, drops games not heard of
// for kStaleMs.
class LanBrowser {
public:
    // `targets`: the IPv4 addresses the query goes to; empty for the broadcast addresses
    // and 127.0.0.1. Null with `error` when no socket can be opened.
    static std::unique_ptr<LanBrowser> open(const HelloMessage& mine, bool english, std::string& error,
                                            uint16_t port = kDiscoveryPort, std::vector<std::string> targets = {});
    ~LanBrowser();
    void update(uint32_t nowMs);
    // Joinable first, then by name and address; at most `limit`.
    std::vector<LanGame> games(size_t limit = 8) const;
    bool searched() const { return searched_; } // a query round has passed
    static constexpr uint32_t kQueryMs = 2500, kStaleMs = 7000, kRoundMs = 1500;

private:
    LanBrowser(std::unique_ptr<UdpSocket> socket, const HelloMessage& mine, bool english, uint16_t port,
               std::vector<std::string> targets);
    void query(uint32_t nowMs);
    std::unique_ptr<UdpSocket> socket_;
    HelloMessage mine_;
    bool english_;
    uint16_t port_;
    std::vector<std::string> targets_;
    std::vector<LanGame> games_;
    uint32_t nonce_ = 0, lastQuery_ = 0, firstQuery_ = 0;
    bool queried_ = false, searched_ = false;
};

} // namespace dtvr
