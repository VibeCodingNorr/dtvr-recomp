// SPDX-License-Identifier: GPL-3.0-only
// TCP transport of the session protocol (no SDL; POSIX sockets; docs/architecture.md
// "Stand B2"). One background thread per endpoint does all socket work with poll(); the
// frame loop sends frames and takes events through mutex-guarded queues and never waits
// for the network. A host listens and numbers its peers from 1; a client has one peer, the
// host (0). Only numeric IPv4 / IPv6 addresses (no name lookup; discovery comes later).
//
// The transport splits the byte stream into frames (FrameReader) and hands out their
// bodies; it does not decode messages or remove duplicates (the authority does). A body
// with type byte 0 is the transport's keepalive, sent after a quiet interval and never
// handed out. A peer is disconnected when it sends nothing for the idle timeout, a frame
// length the protocol refuses, a frame slower than frameDeadlineMs, no first message (its
// Hello) within firstMessageMs, more unpolled messages than maxPendingFrames / Bytes, or
// when more than kMaxQueuedBytes wait to be sent to it; a host takes at most
// maxPerAddress connections from one address and pauses accepting when out of descriptors.
// One pass reads at most 16 x 64 KiB per connection.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dtvr {

// Not an original value: the recomp's default game port.
constexpr uint16_t kDefaultPort = 41997;

struct NetOptions {
    int connectTimeoutMs = 5000;  // a client's connect
    int keepaliveMs = 2000;       // a keepalive frame after this much quiet sending
    int idleTimeoutMs = 15000;    // nothing received for this long: the peer is gone
    int maxPeers = 16;            // a host's connections (8 slots, spectators later)
    int maxPerAddress = 4;        // a host's connections from one source address
    int firstMessageMs = 10000;   // a peer's first complete message (its Hello) within this
    int frameDeadlineMs = 10000;  // a frame begun must be complete within this (slow senders)
    // Messages of one peer received but not yet taken by poll(): above either bound the
    // peer is disconnected (a flooding peer cannot grow the host's memory).
    int maxPendingFrames = 4096;
    size_t maxPendingBytes = 4u * 1024 * 1024;
};

struct NetEvent {
    enum class Kind { Connected, Message, Disconnected, Error } kind = Kind::Message;
    int peer = 0;
    std::vector<uint8_t> body; // Message: the frame body (type byte and payload)
    std::string reason;        // Disconnected / Error: why (German, for the lobby)
    bool closedByPeer = false; // Disconnected: the other side closed the connection (its program ended it)
};

class NetTransport {
public:
    // A host listening on `address` ("" = every address, IPv6 with IPv4 mapped when
    // possible) and `port` (0: any free port, see port()). Null with `error` on failure.
    static std::unique_ptr<NetTransport> host(const std::string& address, uint16_t port, const NetOptions& options,
                                              std::string& error);
    // A client connecting to the host; the result comes as a Connected or Error event.
    static std::unique_ptr<NetTransport> connect(const std::string& address, uint16_t port, const NetOptions& options,
                                                 std::string& error);
    ~NetTransport(); // stops the thread and closes every socket
    NetTransport(const NetTransport&) = delete;
    NetTransport& operator=(const NetTransport&) = delete;

    bool isHost() const { return host_; }
    uint16_t port() const { return port_; } // the bound port of a host

    // Queues a whole frame (ProtocolCodec::encode) for `peer`; false for an unknown peer
    // or a frame the protocol does not allow.
    bool send(int peer, const std::vector<uint8_t>& frame);
    void disconnect(int peer);
    // Moves the events since the last call to `out` (appended).
    void poll(std::vector<NetEvent>& out);

    static constexpr size_t kMaxQueuedBytes = 4u * 1024 * 1024;

private:
    struct Impl;
    NetTransport(bool host, std::unique_ptr<Impl> impl);
    void run();

    bool host_;
    uint16_t port_ = 0;
    std::unique_ptr<Impl> impl_;
    std::thread thread_;
};

} // namespace dtvr
