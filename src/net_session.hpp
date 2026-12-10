// SPDX-License-Identifier: GPL-3.0-only
// A running network game (no SDL; docs/architecture.md "Stand B4"). The host's session
// takes the clients' commands into the authority (as their own client, whatever they
// claim), answers each with an Ack, tells a client when a clock step waits for its view
// (Pending) and takes its PresentationDone, and after every change sends each client its
// PublicState and the messages made since (filtered for it). A client whose connection
// ends pauses the game until the host hands its slot to a computer or plays it himself.
// The client's session sends commands and answers and keeps what the host sent.
#pragma once

#include "host_clock.hpp"
#include "mirror_check.hpp"
#include "net_transport.hpp"
#include "protocol.hpp"
#include "rejoin.hpp"
#include "snapshot.hpp"
#include "vehicle_legs.hpp"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace dtvr {

class NetHostSession {
public:
    // `seats`: each peer and the slot it plays (the lobby's network players).
    NetHostSession(NetTransport& net, Authority& authority, HostClock& clock, Game& game, const Board& board,
                   const std::vector<Town>& towns, std::vector<std::pair<int, int>> seats);
    ~NetHostSession();
    NetHostSession(const NetHostSession&) = delete;
    NetHostSession& operator=(const NetHostSession&) = delete;

    // Network input, then the clients' updates; call once per frame (after the clock steps).
    void update();
    // A slot whose player is gone: the game waits (paused()) until one of these.
    bool paused() const { return !lost_.empty(); }
    const std::set<int>& lostSlots() const { return lost_; }
    bool giveToComputer(int slot); // only where a computer can take over (not inside a human's move)
    bool giveToHost(int slot);     // the host's user plays it on
    // Protocol 32: the host ends the network game for good (to every client of the game; the
    // transport sends it before it closes): their rejoin credentials are of no use any more.
    void endSession() { relay(-1, SessionEndMessage{}); }
    std::vector<std::string> takeNotes();
    void setEnglish(bool english) { english_ = english; }
    // The clients' updates go out at most every `ms` (default 50 ms), all of one change
    // together and in order (state, mirror, messages, cues): about 20 mirrors a second.
    void setPublishInterval(uint32_t ms) { interval_ = ms; }
    // RECOMP: the host window's skippable presentations (ShowState); sent to the clients
    // with the next update when it changed, after the state of that update.
    void setShow(const ShowState& show) { show_ = show; }
    // RECOMP: the slot window a network player reports of his own spin (SlotShowMessage),
    // handed to the window at once, before any later command of his is taken (his
    // CancelRoll reads the host's view of the reels). Only the acting slot's player's.
    void setSlotHook(std::function<void(const SlotShow&)> hook) { slotHook_ = std::move(hook); }
    // RECOMP (protocol 11): the input owner's window input. A network player's (only for his
    // own seat) is handed to the window at once, in the order of his messages (before the
    // commands it produced), and relayed to every other client; InputDone goes out with the
    // host's revision after his commands. shareInput / shareInputDone send the host's own.
    void setInputHooks(std::function<void(const InputMessage&)> input, std::function<void(int, uint64_t)> done) {
        inputHook_ = std::move(input);
        doneHook_ = std::move(done);
    }
    // The slot whose input the host's window takes now (GameWindow::sharedOwner): a network
    // player's input is taken only while he is that owner (tester, round mp-net-hotseat3: a
    // modified client rolled for the host by sending his own slot's keys on the host's turn).
    void setInputOwner(std::function<int()> owner) { inputOwner_ = std::move(owner); }
    // RECOMP (round mp-net-parity8): a network player's input that comes while one of his
    // earlier key presses or button presses / releases has no InputDone yet waits here; it
    // is taken (handed to the window and relayed) when that InputDone has come, after the
    // commands that input made. So every window handles his next input on the state his last
    // one left, as the one hotseat window does, and his machine sends its command from that
    // state (before, a second purchase within a round trip was refused as StaleRevision
    // while every window had played its predicted Plopp02). At most kMaxHeldInputs wait.
    static constexpr size_t kMaxHeldInputs = 512;
    size_t heldInputs(int peer) const;
    size_t heldInputs() const; // of all peers (--net-trace)
    void shareInput(const InputMessage& input) {
        publish(true); // the state the input's point names goes out before it
        relay(-1, input);
    }
    void shareInputDone(int slot) { relay(-1, InputDoneMessage{slot, authority_.revision()}); }
    // RECOMP: view-point drive-ons of the owner (the host's own, or relayed from the acting
    // network player's machine to the other clients and the hook).
    void shareViewPass(const ViewPassMessage& pass) { relay(-1, pass); }
    // RECOMP (protocol 14): a computer's window step the host's window has just made; the
    // state it left goes out before it.
    void shareComputerStep(const ComputerStepMessage& step) {
        publish(true);
        relay(-1, step);
    }
    void setViewPassHook(std::function<void(const ViewPassMessage&)> hook) { viewPassHook_ = std::move(hook); }
    // RECOMP (protocol 12): the start of the host window's frame with its clocks (sent before
    // anything else of the frame), and the start of its input part, which begins with the
    // state the frame logic made. See TickMessage.
    // Protocol 31: after the frame's tick, each client gets the digest of the last mirror
    // sent to it (DigestMessage), so its window has had a frame with that mirror.
    void beginFrame(uint32_t hostMs, uint32_t presentationMs, uint32_t sceneMs);
    void beginEvents();
    uint64_t resyncsSent() const { return resyncsSent_; } // mirrors sent again on a client's request

    // RECOMP (protocol 32, net_session_rejoin.cpp; docs/architecture.md "rejoining"): a
    // connection to the running game is a candidate: a Hello that matches `mine`
    // (ProtocolCodec::mismatch) gets a challenge (the session and a fresh nonce), and a proof
    // of a lost driver's token for it (`table`'s prove) takes that driver back on the new
    // connection (the authority, the seats, the clock's waiting steps); every other is refused
    // with the reason and closed. Without a table every connection of the running game is
    // closed (as before protocol 32).
    void setRejoin(RejoinTable* table, const HelloMessage& mine) {
        rejoin_ = table;
        mine_ = mine;
    }
    // The rejoined player's window has asked for the state (its session runs now): `slot`,
    // its new connection. The host's window sends him what only it holds (its open messages).
    void setRejoinHook(std::function<void(int slot, int peer)> hook) { rejoinHook_ = std::move(hook); }
    uint64_t rejoins() const { return rejoins_; }
    static constexpr size_t kMaxCandidates = 8;          // connections waiting for their Hello
    static constexpr uint32_t kCandidateHelloMs = 10000; // for the Hello and the proof, then closed
    // Notices for one peer (a rejoined window's open messages), in frames of kMaxNotices.
    void sendNotices(int peer, std::vector<Notice> notices);
    // The host window's view for a rejoined window, to every client (before the state).
    void shareRejoinView(const RejoinViewMessage& view) { relay(-1, view); }

private:
    using Clock = std::chrono::steady_clock;
    void candidateEvent(const NetEvent& e);
    void refuseCandidate(int peer, const std::string& reason, RejoinRefusal refusal = RejoinRefusal::None);
    void refuseRejoin(int peer, RejoinRefusal why);
    void readmit(int peer, int slot);
    void closeCandidates();
    LobbyMessage lobbyFor(int peer) const;
    struct Candidate {
        int peer = 0;
        Clock::time_point since;
        bool challenged = false; // its Hello was answered with `nonce` (one proof only)
        RejoinNonce nonce{};
    };
    std::vector<Candidate> candidates_;
    std::vector<std::pair<int, Clock::time_point>> closing_; // refused: closed after the answer went out
    RejoinTable* rejoin_ = nullptr;
    HelloMessage mine_;
    std::set<int> rejoinedPeers_; // readmitted, their window's SnapshotRequest not yet here
    std::function<void(int, int)> rejoinHook_;
    uint64_t rejoins_ = 0;

    void relay(int except, const Message& m); // to every playing peer but `except`
    void takeInput(int peer, int slot, InputMessage in); // checked, then to the window and relayed
    void takeHeldInputs(int peer, int slot);
    struct PeerInput {
        std::deque<bool> outstanding;  // per input taken: true for a press / release (no InputDone yet)
        std::deque<InputMessage> held; // waiting for the InputDone of such an input
        bool holding() const;
    };
    std::map<int, PeerInput> peerInput_;
    std::map<int, DigestMessage> digests_; // per peer: its last mirror's, sent with the next frame
    std::set<int> resync_;                  // peers whose mirror goes out again (protocol 31)
    uint64_t resyncsSent_ = 0;
    TickMessage tick_;
    void publish(bool force = false); // `force`: not held back by the interval
    void announcePending();
    int slotOf(int peer) const;
    void send(int peer, const Message& m) { net_.send(peer, ProtocolCodec::encode(m)); }

    NetTransport& net_;
    Authority& authority_;
    HostClock& clock_;
    Game& game_;
    const Board& board_;
    const std::vector<Town>& towns_;
    std::vector<std::pair<int, int>> seats_;
    std::vector<Notice> collected_;
    CuesMessage cues_; // sounds, films and music cues since the last publish
    uint32_t shuffle_ = 0x9E3779B9u; // the mirrors' deck positions (not the game's generator)
    std::set<uint64_t> announced_;
    std::set<int> lost_;
    uint64_t published_ = ~0ull;
    uint32_t interval_ = 50;
    std::chrono::steady_clock::time_point lastPublish_{};
    std::vector<std::string> notes_;
    bool english_ = false;
    ShowState show_;
    std::optional<ShowState> sentShow_;
    std::function<void(const SlotShow&)> slotHook_;
    std::function<void(const InputMessage&)> inputHook_;
    std::function<void(int, uint64_t)> doneHook_;
    std::function<void(const ViewPassMessage&)> viewPassHook_;
    std::function<int()> inputOwner_;
};

class NetClientSession {
public:
    NetClientSession(NetTransport& net, int peer, int slot, const Board& board, const std::vector<Town>& towns);
    // The game the client's window shows (stage B4b): it takes the host's Mirror messages
    // and gets the messages and cues in its queues; without one they are kept here.
    void setMirror(Game* mirror) { mirror_ = mirror; }
    uint64_t mirrorRevision() const { return mirrorRevision_; }
    bool mirrored() const { return mirrored_; } // a mirror of the host's game was applied

    void update();
    bool lost() const { return lost_; }
    // Protocol 32: the host ended the network game (SessionEndMessage on this session's
    // connection): the rejoin credential is of no use any more.
    bool sessionEnded() const { return sessionEnded_; }
    const std::string& reason() const { return reason_; }
    int slot() const { return slot_; }
    // The last state the host sent (none before the first) and its revision.
    const PublicState* state() const { return state_ ? &*state_ : nullptr; }
    uint64_t revision() const { return revision_; }
    // Sends a command for this client's slot; its id (the Ack names it).
    uint64_t submit(CommandKind kind, int a = 0, int b = -1);
    // Tests: a forged command that claims another slot and client (the host must refuse it).
    uint64_t submitClaiming(int slot, int client, CommandKind kind, int a = 0, int b = -1);
    uint64_t lastSent() const { return lastSent_; } // the id of the last command sent (0: none)
    std::optional<CommandResult> result(uint64_t id) const;
    // RECOMP: this client's last command has no answer yet, or the state it produced has not
    // reached the mirror: the window must not act on the older mirror (e.g. open ONFIELD
    // again right after Würfeln was chosen).
    bool awaitingHost() const;
    std::vector<Notice> takeNotices();
    std::vector<PendingMessage> takePending();
    void presentationDone(uint64_t pending);
    // The client's window reached `kind` (HostClock's mirror hook): the host's Pending for
    // it, if any, is answered.
    void proposed(ClockKind kind);
    // Asks the host for its current state again (after the lobby, which took the stream).
    void requestSnapshot();
    // RECOMP (protocol 31): the host's digests compared with the mirror (mirror_check.hpp);
    // takeCheckLog: its lines for the log (never shown to the player).
    const MirrorCheck& mirrorCheck() const { return check_; }
    std::vector<std::string> takeCheckLog() { return check_.takeLog(); }
    // The host window's presentations as last told (none before the first ShowMessage).
    const ShowState* show() const { return show_ ? &*show_ : nullptr; }
    uint32_t showCount() const { return showCount_; } // ShowMessages taken so far
    // The window's clock (ms); the host's clock minus it, taken when a ShowMessage arrives.
    void setClock(std::function<uint32_t()> clock) { clock_ = std::move(clock); }
    std::optional<uint32_t> hostClockOffset() const { return hostOffset_; }
    // RECOMP: this client's slot window of its own spin, sent when it changed.
    void sendSlotShow(const SlotShow& slot);
    // RECOMP (protocol 11): this client's player's window input (before it is handled) and
    // its end (after); another owner's, relayed by the host, reaches the hooks at once, in
    // order with the mirrors.
    void sendInput(const InputMessage& input);
    void sendInputDone();
    void sendViewPass(const ViewPassMessage& pass);
    void setViewPassHook(std::function<void(const ViewPassMessage&)> hook) { viewPassHook_ = std::move(hook); }
    // Protocol 32: a rejoined player's window runs (the host window's windows then).
    void setRejoinViewHook(std::function<void(const RejoinViewMessage&)> hook) { rejoinViewHook_ = std::move(hook); }
    // The input hook returns false when the window keeps the input until its presentation
    // has reached the owner's point: the host's later messages wait (in order) until release().
    void setInputHooks(std::function<bool(const InputMessage&)> input, std::function<void(int, uint64_t)> done) {
        inputHook_ = std::move(input);
        doneHook_ = std::move(done);
    }
    // RECOMP (protocol 14): a computer's window step of the host's window. The hook returns
    // false when the window keeps it until its presentation is there (a drive): the host's
    // later messages wait (in order) until release().
    void setComputerStepHook(std::function<bool(const ComputerStepMessage&)> hook) { stepHook_ = std::move(hook); }
    // Protocol 12: this client's own input as the host sent it back (in the frame it took it).
    void setOwnInputHook(std::function<void(const InputMessage&)> hook) { ownHook_ = std::move(hook); }
    void release();
    bool held() const { return held_; }
    // RECOMP (protocol 12): the host's frames (TickMessage). update() takes at most one host
    // frame, kPresentationDelayMs after the host made it (on the host clock, estimated from
    // the ticks' arrival), up to its input part; drainEvents() takes the input part. A client
    // that has fallen behind takes the older frames whole. Messages before the first tick
    // are taken at once.
    static constexpr uint32_t kPresentationDelayMs = 40;
    void drainEvents();
    // The host frame the window shows now (none before the first).
    const TickMessage* frame() const { return frame_ ? &*frame_ : nullptr; }
    bool frameTaken() const { return frameTaken_; } // a host frame was taken by the last update()
    // RECOMP (round mp-net-parity9): the players' fields of every mirror taken since the last
    // call, each with the host frame time its drive started from (vehicle_legs.hpp FieldMark).
    std::vector<FieldMark> takeFieldMarks() { return std::exchange(fieldMarks_, {}); }

private:
    NetTransport& net_;
    int peer_, slot_;
    const Board& board_;
    const std::vector<Town>& towns_;
    std::optional<PublicState> state_;
    uint64_t revision_ = 0, nextId_ = 1;
    std::map<uint64_t, CommandResult> results_;
    std::vector<Notice> notices_;
    std::vector<PendingMessage> pending_;
    std::map<ClockKind, uint64_t> reached_; // steps the window reached before their Pending
    Game* mirror_ = nullptr;
    uint64_t mirrorRevision_ = 0;
    bool mirrored_ = false;
    uint64_t lastSent_ = 0;
    std::optional<ShowState> show_;
    std::optional<SlotShow> sentSlot_;
    uint32_t showCount_ = 0;
    std::function<uint32_t()> clock_;
    std::optional<uint32_t> hostOffset_;
    enum class Part { Frame, Events };
    void drain(Part part);
    void catchUp();
    bool due(const TickMessage& t) const;
    void noteTick(const TickMessage& t);
    std::optional<TickMessage> frame_;
    bool frameTaken_ = false;
    void noteDrive(const TickMessage& t); // the host's drive time of the messages after `t`
    uint32_t lastFramePresentation_ = 0, driveSince_ = 0;
    std::vector<FieldMark> fieldMarks_; // at most kMaxFieldMarks, the latest
    static constexpr size_t kMaxFieldMarks = 256;
    std::deque<int32_t> offsets_; // host clock minus this clock at the ticks' arrival (the latest)
    void handle(Message& m);
    std::deque<Message> inbox_; // decoded, not yet taken (held behind a waiting input)
    bool held_ = false;
    std::function<bool(const InputMessage&)> inputHook_;
    std::function<void(const ViewPassMessage&)> viewPassHook_;
    std::function<void(const RejoinViewMessage&)> rejoinViewHook_;
    std::function<void(int, uint64_t)> doneHook_;
    std::function<void(const InputMessage&)> ownHook_;
    std::function<bool(const ComputerStepMessage&)> stepHook_;
    MirrorCheck check_;
    bool lost_ = false;
    bool sessionEnded_ = false;
    std::string reason_;
};

} // namespace dtvr
