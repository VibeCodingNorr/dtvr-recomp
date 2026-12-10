// SPDX-License-Identifier: GPL-3.0-only
#include "net_transport.hpp"

#include "protocol.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <map>
#include <thread>
#include <chrono>
#include <cstring>

namespace dtvr {

namespace {

using Clock = std::chrono::steady_clock;

// An owned file descriptor.
class Fd {
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    ~Fd() { reset(); }
    Fd(Fd&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
    Fd& operator=(Fd&& o) noexcept {
        if (this != &o) { reset(); fd_ = o.fd_; o.fd_ = -1; }
        return *this;
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int get() const { return fd_; }
    void reset() {
        if (fd_ >= 0) ::close(fd_);
        fd_ = -1;
    }
private:
    int fd_;
};

std::string systemError(const char* what) { return std::string(what) + ": " + std::strerror(errno); }

// Numeric addresses only (AI_NUMERICHOST): no name lookup.
bool resolve(const std::string& address, uint16_t port, bool passive, sockaddr_storage& out, socklen_t& length,
             std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV | (passive ? AI_PASSIVE : 0);
    addrinfo* list = nullptr;
    const std::string service = std::to_string(port);
    const int rc = ::getaddrinfo(address.empty() ? nullptr : address.c_str(), service.c_str(), &hints, &list);
    if (rc != 0 || !list) {
        error = "Adresse ungueltig (nur IPv4 / IPv6 als Zahlen): " + address;
        return false;
    }
    std::memcpy(&out, list->ai_addr, list->ai_addrlen);
    length = list->ai_addrlen;
    ::freeaddrinfo(list);
    return true;
}

void tune(int fd) {
    const int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    ::setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
}

const std::vector<uint8_t> kKeepalive{1, 0, 0, 0, 0}; // a body of one byte: type 0
constexpr int kReadsPerPass = 16; // recv() calls per connection and pass (64 KiB each)

// The source address without its port (the per-address limit).
std::string hostPart(const sockaddr_storage& a) {
    if (a.ss_family == AF_INET) {
        const auto* v4 = reinterpret_cast<const sockaddr_in*>(&a);
        return std::string(reinterpret_cast<const char*>(&v4->sin_addr), sizeof v4->sin_addr);
    }
    if (a.ss_family == AF_INET6) {
        const auto* v6 = reinterpret_cast<const sockaddr_in6*>(&a);
        return std::string(reinterpret_cast<const char*>(&v6->sin6_addr), sizeof v6->sin6_addr);
    }
    return {};
}

} // namespace

struct NetTransport::Impl {
    struct Conn {
        int id = 0;
        Fd fd;
        FrameReader reader;
        std::vector<uint8_t> out;
        size_t sent = 0;
        Clock::time_point lastIn, lastOut, started, frameSince;
        bool connecting = false;
        bool accepted = false;   // a host's peer: the first-message deadline applies
        bool gotMessage = false; // a complete message (not a keepalive) has come
        bool inFrame = false;    // bytes of an unfinished frame are buffered since frameSince
        std::string address;     // a host's peer: its source address (hostPart)
    };

    NetOptions options;
    Fd listen, wakeRead, wakeWrite;
    std::atomic<bool> stop{false};
    std::mutex mutex;                                            // guards the six below
    std::vector<NetEvent> events;                                // to the frame loop
    std::vector<std::pair<int, std::vector<uint8_t>>> outgoing;  // from the frame loop
    std::map<int, size_t> outgoingBytes;                         // per peer, not yet taken by the thread
    std::map<int, std::pair<int, size_t>> pending;               // per peer: messages, bytes not polled
    std::vector<int> closeRequests;
    std::vector<int> livePeers;
    Clock::time_point acceptPausedUntil{};                      // after EMFILE / ENFILE
    std::vector<std::unique_ptr<Conn>> conns;                    // the thread's alone
    int nextPeer = 1;

    // False when a Message leaves the peer above its bounds of unpolled messages.
    bool push(NetEvent e) {
        std::lock_guard<std::mutex> lock(mutex);
        bool within = true;
        if (e.kind == NetEvent::Kind::Connected) livePeers.push_back(e.peer);
        if (e.kind == NetEvent::Kind::Disconnected || e.kind == NetEvent::Kind::Error)
            livePeers.erase(std::remove(livePeers.begin(), livePeers.end(), e.peer), livePeers.end());
        if (e.kind == NetEvent::Kind::Message) {
            auto& [frames, bytes] = pending[e.peer];
            ++frames;
            bytes += e.body.size();
            within = frames <= options.maxPendingFrames && bytes <= options.maxPendingBytes;
        }
        events.push_back(std::move(e));
        return within;
    }
    void wake() {
        const char c = 1;
        [[maybe_unused]] const ssize_t n = ::write(wakeWrite.get(), &c, 1);
    }
    bool makeWakePipe(std::string& error) {
        int fds[2];
        if (::pipe2(fds, O_NONBLOCK | O_CLOEXEC) != 0) { error = systemError("pipe"); return false; }
        wakeRead = Fd(fds[0]);
        wakeWrite = Fd(fds[1]);
        return true;
    }
    void drop(size_t index, NetEvent::Kind kind, const std::string& reason) {
        NetEvent e;
        e.kind = kind;
        e.peer = conns[index]->id;
        e.reason = reason;
        conns.erase(conns.begin() + long(index));
        push(std::move(e));
    }
};

NetTransport::NetTransport(bool host, std::unique_ptr<Impl> impl) : host_(host), impl_(std::move(impl)) {}

std::unique_ptr<NetTransport> NetTransport::host(const std::string& address, uint16_t port, const NetOptions& options,
                                                 std::string& error) {
    auto impl = std::make_unique<Impl>();
    impl->options = options;
    if (!impl->makeWakePipe(error)) return nullptr;
    sockaddr_storage where{};
    socklen_t length = 0;
    Fd fd;
    if (address.empty()) { // every address: IPv6 with IPv4 mapped, or IPv4 alone
        if (resolve("::", port, true, where, length, error)) fd = Fd(::socket(AF_INET6, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
        if (fd.get() >= 0) {
            const int zero = 0;
            ::setsockopt(fd.get(), IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof zero);
        } else if (!resolve("0.0.0.0", port, true, where, length, error)) {
            return nullptr;
        }
    } else if (!resolve(address, port, true, where, length, error)) {
        return nullptr;
    }
    if (fd.get() < 0) fd = Fd(::socket(where.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (fd.get() < 0) { error = systemError("socket"); return nullptr; }
    const int one = 1;
    ::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (::bind(fd.get(), reinterpret_cast<sockaddr*>(&where), length) != 0) { error = systemError("bind"); return nullptr; }
    if (::listen(fd.get(), 16) != 0) { error = systemError("listen"); return nullptr; }
    sockaddr_storage bound{};
    socklen_t boundLength = sizeof bound;
    ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&bound), &boundLength);
    const uint16_t boundPort = ntohs(bound.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6*>(&bound)->sin6_port
                                                                  : reinterpret_cast<sockaddr_in*>(&bound)->sin_port);
    impl->listen = std::move(fd);
    std::unique_ptr<NetTransport> t(new NetTransport(true, std::move(impl)));
    t->port_ = boundPort;
    t->thread_ = std::thread([p = t.get()] { p->run(); });
    return t;
}

std::unique_ptr<NetTransport> NetTransport::connect(const std::string& address, uint16_t port,
                                                    const NetOptions& options, std::string& error) {
    auto impl = std::make_unique<Impl>();
    impl->options = options;
    if (!impl->makeWakePipe(error)) return nullptr;
    sockaddr_storage where{};
    socklen_t length = 0;
    if (address.empty() || !resolve(address, port, false, where, length, error)) {
        if (error.empty()) error = "Adresse fehlt";
        return nullptr;
    }
    Fd fd(::socket(where.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (fd.get() < 0) { error = systemError("socket"); return nullptr; }
    tune(fd.get());
    if (::connect(fd.get(), reinterpret_cast<sockaddr*>(&where), length) != 0 && errno != EINPROGRESS) {
        error = systemError("connect");
        return nullptr;
    }
    auto conn = std::make_unique<Impl::Conn>();
    conn->id = 0; // the host
    conn->fd = std::move(fd);
    conn->connecting = true;
    conn->started = conn->lastIn = conn->lastOut = Clock::now();
    impl->conns.push_back(std::move(conn));
    std::unique_ptr<NetTransport> t(new NetTransport(false, std::move(impl)));
    t->port_ = port;
    t->thread_ = std::thread([p = t.get()] { p->run(); });
    return t;
}

NetTransport::~NetTransport() {
    impl_->stop = true;
    impl_->wake();
    if (thread_.joinable()) thread_.join();
}

bool NetTransport::send(int peer, const std::vector<uint8_t>& frame) {
    if (frame.size() < 5 || frame.size() > kMaxFrameBytes + 4) return false;
    uint32_t length = 0;
    for (int i = 0; i < 4; ++i) length |= uint32_t(frame[size_t(i)]) << (8 * i);
    if (length + 4 != frame.size() || frame[4] == 0) return false; // type 0 is the keepalive's
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (std::find(impl_->livePeers.begin(), impl_->livePeers.end(), peer) == impl_->livePeers.end()) return false;
        size_t& queued = impl_->outgoingBytes[peer]; // bounded before the thread takes it, too
        if (queued + frame.size() > kMaxQueuedBytes) return false;
        queued += frame.size();
        impl_->outgoing.emplace_back(peer, frame);
    }
    impl_->wake();
    return true;
}

void NetTransport::disconnect(int peer) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->closeRequests.push_back(peer);
    }
    impl_->wake();
}

void NetTransport::poll(std::vector<NetEvent>& out) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    for (NetEvent& e : impl_->events) out.push_back(std::move(e));
    impl_->events.clear();
    impl_->pending.clear();
}

void NetTransport::run() {
    Impl& m = *impl_;
    std::vector<uint8_t> buffer(64 * 1024);
    std::vector<pollfd> fds;
    const auto ms = [](int v) { return std::chrono::milliseconds(v); };
    while (!m.stop) {
        std::vector<std::pair<int, std::vector<uint8_t>>> outgoing;
        std::vector<int> closes;
        {
            std::lock_guard<std::mutex> lock(m.mutex);
            outgoing.swap(m.outgoing);
            m.outgoingBytes.clear();
            closes.swap(m.closeRequests);
        }
        for (auto& [peer, frame] : outgoing)
            for (auto& c : m.conns)
                if (c->id == peer && !c->connecting) c->out.insert(c->out.end(), frame.begin(), frame.end());
        for (int peer : closes)
            for (size_t i = 0; i < m.conns.size(); ++i)
                if (m.conns[i]->id == peer) { m.drop(i, NetEvent::Kind::Disconnected, "getrennt"); break; }
        fds.clear();
        fds.push_back({m.wakeRead.get(), POLLIN, 0});
        const bool listening = m.listen.get() >= 0 && Clock::now() >= m.acceptPausedUntil;
        if (listening) fds.push_back({m.listen.get(), POLLIN, 0});
        const size_t first = fds.size();
        for (auto& c : m.conns) {
            short events = POLLIN;
            if (c->connecting || c->sent < c->out.size()) events |= POLLOUT;
            fds.push_back({c->fd.get(), events, 0});
        }
        if (::poll(fds.data(), fds.size(), 50) < 0 && errno != EINTR) {
            NetEvent e;
            e.kind = NetEvent::Kind::Error;
            e.peer = -1;
            e.reason = systemError("Netzwerkfehler (poll)");
            m.push(std::move(e));
            break;
        }
        const Clock::time_point now = Clock::now();
        if (fds[0].revents & POLLIN) {
            char drain[64];
            while (::read(m.wakeRead.get(), drain, sizeof drain) > 0) {}
        }
        if (listening && (fds[1].revents & POLLIN)) {
            for (;;) {
                sockaddr_storage from{};
                socklen_t fromLength = sizeof from;
                Fd fd(::accept4(m.listen.get(), reinterpret_cast<sockaddr*>(&from), &fromLength,
                                SOCK_NONBLOCK | SOCK_CLOEXEC));
                if (fd.get() < 0) {
                    // Out of descriptors: the waiting connection stays queued; without a
                    // pause poll() would report it at once again (a busy loop).
                    if (errno == EMFILE || errno == ENFILE) m.acceptPausedUntil = now + ms(100);
                    break;
                }
                if (int(m.conns.size()) >= m.options.maxPeers) continue; // full: closed at once
                const std::string address = hostPart(from);
                int same = 0;
                for (const auto& other : m.conns) same += other->address == address;
                if (same >= m.options.maxPerAddress) continue; // too many from one address
                tune(fd.get());
                auto c = std::make_unique<Impl::Conn>();
                c->id = m.nextPeer++;
                c->fd = std::move(fd);
                c->accepted = true;
                c->address = address;
                c->started = c->lastIn = c->lastOut = now;
                NetEvent e;
                e.kind = NetEvent::Kind::Connected;
                e.peer = c->id;
                m.conns.push_back(std::move(c));
                m.push(std::move(e));
            }
        }
        // Connections (polled ones first; new ones from accept wait for the next pass).
        const size_t polled = fds.size() - first;
        for (size_t i = 0, k = 0; i < m.conns.size() && k < polled; ++k) {
            Impl::Conn& c = *m.conns[i];
            const short re = fds[first + k].revents;
            if (c.connecting) {
                if (re & (POLLOUT | POLLERR | POLLHUP)) {
                    int err = 0;
                    socklen_t len = sizeof err;
                    ::getsockopt(c.fd.get(), SOL_SOCKET, SO_ERROR, &err, &len);
                    if (err != 0) { m.drop(i, NetEvent::Kind::Error, std::string("Verbindung fehlgeschlagen: ") + std::strerror(err)); continue; }
                    c.connecting = false;
                    c.lastIn = c.lastOut = now;
                    NetEvent e;
                    e.kind = NetEvent::Kind::Connected;
                    e.peer = c.id;
                    m.push(std::move(e));
                } else if (now - c.started > ms(m.options.connectTimeoutMs)) {
                    m.drop(i, NetEvent::Kind::Error, "Zeitueberschreitung beim Verbinden");
                    continue;
                }
                ++i;
                continue;
            }
            bool gone = false;
            if (re & (POLLIN | POLLHUP | POLLERR)) {
                std::string closed; // the other side's end, after the frames read before it
                for (int reads = 0; reads < kReadsPerPass; ++reads) { // the rest in the next pass
                    const ssize_t n = ::recv(c.fd.get(), buffer.data(), buffer.size(), 0);
                    if (n > 0) {
                        c.lastIn = now;
                        c.reader.push(buffer.data(), size_t(n));
                        continue;
                    }
                    if (n == 0) closed = "Verbindung beendet";
                    else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) closed = systemError("recv");
                    break;
                }
                {
                    bool ok = true, within = true;
                    while (within && ok) {
                        auto body = c.reader.next(ok);
                        if (!body) break;
                        if (body->size() == 1 && (*body)[0] == 0) continue; // keepalive
                        c.gotMessage = true;
                        NetEvent e;
                        e.kind = NetEvent::Kind::Message;
                        e.peer = c.id;
                        e.body = std::move(*body);
                        within = m.push(std::move(e));
                    }
                    if (!ok) { m.drop(i, NetEvent::Kind::Error, "ungueltiger Rahmen"); gone = true; }
                    else if (!within) { m.drop(i, NetEvent::Kind::Disconnected, "zu viele unverarbeitete Nachrichten"); gone = true; }
                    else if (!closed.empty()) { m.drop(i, NetEvent::Kind::Disconnected, closed); gone = true; }
                }
            }
            if (gone) continue;
            if (c.sent < c.out.size() && (re & POLLOUT)) {
                const ssize_t n = ::send(c.fd.get(), c.out.data() + c.sent, c.out.size() - c.sent, MSG_NOSIGNAL);
                if (n > 0) {
                    c.sent += size_t(n);
                    c.lastOut = now;
                    if (c.sent == c.out.size()) { c.out.clear(); c.sent = 0; }
                } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    m.drop(i, NetEvent::Kind::Disconnected, systemError("send"));
                    continue;
                }
            }
            // A frame begun must be finished in time (a sender trickling bytes keeps lastIn
            // fresh), and a host's peer must send its first message (the Hello) in time.
            if (c.reader.buffered() == 0) c.inFrame = false;
            else if (!c.inFrame) { c.inFrame = true; c.frameSince = now; }
            if (c.inFrame && now - c.frameSince > ms(m.options.frameDeadlineMs)) {
                m.drop(i, NetEvent::Kind::Disconnected, "Rahmen kam zu langsam");
                continue;
            }
            if (c.accepted && !c.gotMessage && now - c.started > ms(m.options.firstMessageMs)) {
                m.drop(i, NetEvent::Kind::Disconnected, "keine Anmeldung");
                continue;
            }
            if (now - c.lastIn > ms(m.options.idleTimeoutMs)) {
                m.drop(i, NetEvent::Kind::Disconnected, "Zeitueberschreitung (keine Daten)");
                continue;
            }
            if (c.out.size() - c.sent > kMaxQueuedBytes) {
                m.drop(i, NetEvent::Kind::Disconnected, "Gegenstelle nimmt keine Daten an");
                continue;
            }
            if (c.out.empty() && now - c.lastOut >= ms(m.options.keepaliveMs)) {
                c.out = kKeepalive;
                c.sent = 0;
            }
            ++i;
        }
    }
    // Stopping: what was queued still goes out, at most 0.3 s (a session's last message,
    // protocol 32's SessionEnd).
    {
        std::lock_guard<std::mutex> lock(m.mutex);
        for (auto& [peer, frame] : m.outgoing)
            for (auto& c : m.conns)
                if (c->id == peer && !c->connecting) c->out.insert(c->out.end(), frame.begin(), frame.end());
        m.outgoing.clear();
    }
    std::vector<int> open; // the established connections
    for (auto& c : m.conns)
        if (!c->connecting) open.push_back(c->fd.get());
    const Clock::time_point until = Clock::now() + ms(300);
    for (bool left = true; left && Clock::now() < until;) {
        left = false;
        for (auto& c : m.conns) {
            if (c->connecting || c->sent >= c->out.size()) continue;
            const ssize_t n = ::send(c->fd.get(), c->out.data() + c->sent, c->out.size() - c->sent, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n > 0) c->sent += size_t(n);
            else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) c->sent = c->out.size(); // gone
            left = left || c->sent < c->out.size();
        }
        if (left) std::this_thread::sleep_for(ms(5));
    }
    // Their end follows the data (FIN), and what the other side still sends is read until it
    // closes too: a close with unread data would reset the connection and could drop the
    // last message at the other side. Within the same 0.3 s.
    for (int fd : open) ::shutdown(fd, SHUT_WR);
    while (!open.empty() && Clock::now() < until) {
        for (size_t i = 0; i < open.size();) {
            const ssize_t n = ::recv(open[i], buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) open.erase(open.begin() + long(i));
            else ++i;
        }
        if (!open.empty()) std::this_thread::sleep_for(ms(5));
    }
    m.conns.clear(); // closes the sockets
}

} // namespace dtvr
