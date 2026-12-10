// SPDX-License-Identifier: GPL-3.0-only
// The network lobby's logic (no SDL; docs/architecture.md "Stand B3"): a host takes
// joiners over the TCP transport, compares their Hello with its own (protocol, rules, save
// format, edition, game data), asks its user to confirm each one, assigns the eight player
// slots (open, the host's human, a network player, a computer) like PLAYER's buttons and
// starts the game; a client connects, says Hello and follows the host's lobby.
#pragma once

#include "lan_discovery.hpp"
#include "net_transport.hpp"
#include "protocol.hpp"
#include "rejoin.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dtvr {

// A lobby event for a window that asks or tells the host's user (PLAYER as the lobby, recomp):
// a joiner who left (or whose slot was freed) and a join refused by the rules (another
// edition, a full game). The texts are the notes' (German or English).
struct LobbyEvent {
    enum class Kind { Left, Refused } kind = Kind::Left;
    int peer = 0;
    std::string text;
};

class LobbyHost {
public:
    struct Peer {
        int peer = 0;
        enum class State { AwaitingHello, AwaitingApproval, Joined } state = State::AwaitingHello;
        std::string name; // from its Hello
        uint32_t since = 0; // when it connected (the Hello deadline)
    };
    static constexpr uint32_t kHelloMs = 10000; // a connection without its Hello is closed
    void setHelloDeadline(uint32_t ms) { helloMs_ = ms; } // tests
    static constexpr int kMaxJoined = kPlayerSlots - 1; // the host keeps at least one slot

    // Listens on every address at `port`. `names`: the drivers' names (texts 120-127).
    static std::unique_ptr<LobbyHost> open(uint16_t port, const HelloMessage& mine, const Board& board,
                                           const std::vector<Town>& towns,
                                           const std::array<std::string, kPlayerSlots>& names, std::string& error,
                                           const std::string& address = "", const NetOptions& options = NetOptions{});

    // Network events; `nowMs` for closing refused joiners after their answer went out.
    void update(uint32_t nowMs);
    uint16_t port() const { return net_->port(); }
    const std::array<LobbySlot, kPlayerSlots>& slots() const { return slots_; }
    const std::vector<Peer>& peers() const { return peers_; }
    // Messages for the user since the last call (German or English by `english`).
    std::vector<std::string> takeNotes();
    // The events since the last call (a separate queue from the notes).
    std::vector<LobbyEvent> takeEvents();
    void setEnglish(bool english) { english_ = english; }

    // The host's user confirms (or refuses) a joiner whose Hello matched.
    bool approve(int peer, bool accept, uint32_t nowMs);
    // PLAYER's buttons: a slot is open, the host's human, a computer or `peer`'s (joined;
    // a peer plays one slot, an earlier one of his is opened).
    bool setSlot(int slot, LobbySlotKind kind, int peer = 0);
    // RECOMP (user decision 2026-12-02): a saved network game reopened by the host. Its
    // slots are fixed by the save (status 0 open, 2 computer, 1 the host's human) except the
    // network players' (their names in `seats`): those wait (LobbySlotKind::Waiting) for the
    // joiner of that name (namesMatch) or for the host's choice.
    void resume(const std::array<uint8_t, kPlayerSlots>& status, const std::array<std::string, kPlayerSlots>& seats);
    bool resumed() const { return resumed_; }
    // The saved network player's name of a slot that was one (empty otherwise).
    const std::string& savedSeat(int slot) const { return seats_[size_t(slot & 7)]; }
    // The waiting slot saved for `name` (the name codes' comparison, A-Z folded), -1 none.
    int waitingSlotFor(const std::string& name) const;
    // Names compared as seg10:22CA does (A-Z folded to a-z, other bytes as they are).
    static bool namesMatch(const std::string& a, const std::string& b);
    // RECOMP (user decision 2026-12-02): a confirmed joiner's own choice of a driver before
    // the start (SeatRequestMessage): only a slot that is open or a computer's; his earlier
    // slot goes back to what it was before he took it (open or computer). False otherwise.
    bool requestSeat(int peer, int slot);
    // What a network player's slot was before he took it (open or computer).
    LobbySlotKind origin(int slot) const { return origin_[size_t(slot & 7)]; }
    // RECOMP: the host's user removes a joiner (Ja to "Soll Mitspieler ... entfernt werden?"):
    // the joiner hears `reason` (JoinResult refused), the connection ends after it and his
    // driver is off. False for an unknown peer or after the start.
    bool removePeer(int peer, const std::string& reason, uint32_t nowMs);
    // At least two players, at least one human, and every joined peer has a slot.
    bool canStart() const;
    // [Player] P0..P7 for the new game: 0 open, 1 human (the host's or a remote one), 2 computer.
    std::array<uint8_t, kPlayerSlots> statuses() const;
    // Tells every peer the game starts; false when canStart() does not hold.
    bool start();
    bool started() const { return started_; }
    // The host's own driver name (slot 0 while it is the host's player).
    void setHostName(const std::string& name);
    // A driver's name for a slot that is no network player's (PLAYER's name fields when
    // PLAYER is the host's lobby, recomp); broadcast when it changed.
    void setDriverName(int slot, const std::string& name);
    NetTransport& transport() { return *net_; }
    // Recomp: answer LAN discovery queries (src/lan_discovery.hpp) on `udpPort` while the
    // lobby is open and the game has not started; false with `error` (the lobby works on).
    bool startDiscovery(uint16_t udpPort, const std::string& programVersion, std::string& error,
                        const std::string& address = "");
    // What a discovery answer says now (name, versions, edition, data, free drivers, port).
    LanAnswer discoveryAnswer() const;
    // RECOMP (protocol 32, rejoin.hpp): the credentials of the network players' drivers,
    // issued at start(); the session's running game is answered on the LAN while `lost`
    // drivers wait for their players (updateRunning, per frame of the running game).
    RejoinTable& rejoin() { return rejoin_; }
    const HelloMessage& hello() const { return mine_; }
    bool english() const { return english_; }
    void updateRunning(uint32_t nowMs, int lost);

private:
    LobbyHost(std::unique_ptr<NetTransport> net, const HelloMessage& mine, const Board& board,
              const std::vector<Town>& towns, const std::array<std::string, kPlayerSlots>& names);
    Peer* find(int peer);
    std::string nameOf(int slot, LobbySlotKind kind) const; // a waiting slot: the saved name
    void broadcast();
    void send(int peer, const Message& m);
    void note(const std::string& german, const std::string& english) { notes_.push_back(english_ ? english : german); }
    void event(LobbyEvent::Kind kind, int peer) { events_.push_back({kind, peer, notes_.back()}); } // after note()

    std::unique_ptr<NetTransport> net_;
    HelloMessage mine_;
    const Board& board_;
    const std::vector<Town>& towns_;
    std::array<std::string, kPlayerSlots> names_;
    std::array<LobbySlot, kPlayerSlots> slots_{};
    std::array<LobbySlotKind, kPlayerSlots> origin_{}; // a network player's slot before him
    std::array<std::string, kPlayerSlots> seats_;      // a reopened game's saved network players
    bool resumed_ = false;
    std::vector<Peer> peers_;
    std::vector<std::pair<int, uint32_t>> closing_; // refused peers: disconnect after the answer
    std::vector<std::string> notes_;
    std::vector<LobbyEvent> events_;
    bool english_ = false, started_ = false;
    uint32_t helloMs_ = kHelloMs;
    std::unique_ptr<LanResponder> discovery_;
    std::string programVersion_;
    RejoinTable rejoin_;
    int lost_ = 0; // a running game's drivers waiting for their players (the LAN answer)
};

class LobbyClient {
public:
    enum class State { Connecting, WaitingApproval, Joined, Started, Refused, Lost };
    static std::unique_ptr<LobbyClient> join(const std::string& address, uint16_t port, const HelloMessage& mine,
                                             const Board& board, const std::vector<Town>& towns, std::string& error,
                                             const NetOptions& options = NetOptions{});
    void update();
    State state() const { return state_; }
    const std::string& reason() const { return reason_; } // Refused / Lost: why
    bool everConnected() const { return everConnected_; } // the TCP connection was made
    bool wasJoined() const { return wasJoined_; }         // the host had accepted him
    // RECOMP: asks the host for this driver (only once joined, before the start).
    bool requestSeat(int slot);
    const LobbyMessage& lobby() const { return lobby_; }
    int peer() const { return peer_; }
    NetTransport& transport() { return *net_; }
    // RECOMP (protocol 32): the host's credential for this joiner's driver (once, when the
    // game starts) and the host as joined (the stored record's address and port).
    std::optional<RejoinCredential> takeCredential() { return std::exchange(credential_, std::nullopt); }
    // The stored credential for this host (before the first update): it answers a running
    // game's challenge of the same session with its proof, never with the token. A lobby
    // sends no challenge and learns nothing of it.
    void setRejoinKey(const RejoinCredential& key) { key_ = key; }
    // A session whose stored credential will never take a driver back (another game runs
    // there, or the host refused it for good): the caller forgets its record. Once.
    std::optional<uint64_t> takeForgotten() { return std::exchange(forgotten_, std::nullopt); }
    const std::string& address() const { return address_; }
    uint16_t port() const { return port_; }

private:
    LobbyClient(std::unique_ptr<NetTransport> net, const HelloMessage& mine, const Board& board,
                const std::vector<Town>& towns);
    std::unique_ptr<NetTransport> net_;
    HelloMessage mine_;
    const Board& board_;
    const std::vector<Town>& towns_;
    State state_ = State::Connecting;
    bool everConnected_ = false, wasJoined_ = false;
    std::string reason_;
    LobbyMessage lobby_;
    int peer_ = 0;
    std::optional<RejoinCredential> credential_;
    bool credentialSeen_ = false; // one per connection, only before the start
    std::optional<RejoinCredential> key_;
    bool proofSent_ = false;
    std::optional<uint64_t> forgotten_;
    void answerChallenge(const RejoinChallengeMessage& c);
    std::string address_;
    uint16_t port_ = 0;
};

} // namespace dtvr
