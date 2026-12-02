// SPDX-License-Identifier: GPL-3.0-only
// The host's clock (no SDL; docs/architecture.md "Stand A3b").
//
// The host's own window is the timing source: its presentation carries every duration
// traced in rally.exe (docs/formats.md: the slot window's lever and reel passes, the
// seg6:0F60 pauses, the computer's replay waits, the Risiko waits, STAT's and the offer's
// timeouts, the year balance's timeline). When it reaches a clock step it proposes it
// here. Where rally.exe waits for a human's view to end (his slot window, his vehicle on
// its last field, the balloon, the windows of his stop) and that human sits at another
// machine, the step waits for that client's PresentationDone, or for the timeout
// (network policy, user decision 2026-12-01: only the affected or acting player is waited
// for). The year balance's show is the host's (only the host skips it, user decision).
// Locally every step is made at once, in the order proposed: the same calls as before.
#pragma once

#include "authority.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

namespace dtvr {

// Mirror: a network client's window (stage B4b). Its game is the host's mirror and never
// steps itself: a proposed step only answers the host's Pending for it (the hook).
enum class AckPolicy : uint8_t { Local, Network, Mirror };

struct PendingStep {
    uint64_t id = 0;          // named by the PresentationDone answer
    ClockStep step;
    int client = kHostClient; // whose presentation the host waits for
    uint64_t since = 0;       // host time of the proposal (ms)
    uint64_t revision = 0;    // the authority's revision at the proposal
    bool done = false;        // answered or timed out; made once all before it are made
};

struct PresentationDone {
    uint64_t pending = 0; // PendingStep::id
    int client = kHostClient;
};

class HostClock {
public:
    // Not an original duration: the network's wait for a remote view before the host goes
    // on without it (to be confirmed with the user before network play is enabled).
    static constexpr uint32_t kDefaultAckTimeoutMs = 10000;

    HostClock(Authority& authority, AckPolicy policy, uint32_t ackTimeoutMs = kDefaultAckTimeoutMs)
        : authority_(authority), policy_(policy), timeout_(ackTimeoutMs) {}

    AckPolicy policy() const { return policy_; }
    void setPolicy(AckPolicy policy) { policy_ = policy; }
    void setMirrorHook(std::function<void(const ClockStep&)> hook) { mirrorHook_ = std::move(hook); }
    uint64_t now() const { return now_; }

    // The client whose view a step waits for: the acting human's owner for FinishSpin,
    // SettleLastField, FlightReturn and AutoEndTurn; kHostClient for every other step.
    static int waitsFor(const Authority& authority, ClockKind kind);

    struct Proposal {
        bool made = false;  // made now (event valid); otherwise queued as `pending`
        ClockEvent event;
        uint64_t pending = 0;
    };
    // The host's presentation has reached `step`. It is made at once when the policy is
    // local, or it waits for the host's own view, and nothing is queued before it. A step of
    // the same kind already queued is not queued twice (the window proposes it every frame).
    Proposal propose(const ClockStep& step);
    Proposal propose(ClockKind kind) { return propose(ClockStep{kind, CommandKind::Roll, 0, -1}); }
    // RECOMP: whether a queued step still applies. A step whose state the game has left
    // meanwhile (the spin taken back or finished, the last field settled by a held arrow's
    // Step, the turn ended) is dropped unmade instead of blocking the queue until the
    // timeout (round mp-net-turn2: a remote player's held arrow settled his last field by
    // a Step, and his SettleLastField blocked every later step for 10 s).
    static bool applies(const Game& game, const ClockStep& step);
    // RECOMP: the steps that wait for a decision of the acting human (FinishSpin: his
    // lever and keys in the slot window; AutoEndTurn: his town dialog, card window and
    // messages) wait for his answer without the timeout; a lost client's answer is given
    // by release(). The others (his vehicle, the balloon) are presentations only.
    static bool waitsForDecision(ClockKind kind) { return kind == ClockKind::FinishSpin || kind == ClockKind::AutoEndTurn; }
    // RECOMP: `client` is gone or its slot is played here now: its steps count as answered
    // (made with the next advance()).
    void release(int client);
    // The waiting client's answer. False for an unknown id or another client. The queue's
    // done head steps are made in order; their events are appended to `made`.
    bool presentationDone(const PresentationDone& ack, std::vector<ClockEvent>* made = nullptr);
    // Host time passes; steps waiting longer than the timeout count as answered.
    std::vector<ClockEvent> advance(uint32_t ms);
    std::vector<ClockEvent> advanceTo(uint64_t now) { return advance(now > now_ ? uint32_t(now - now_) : 0); }

    const std::deque<PendingStep>& pending() const { return pending_; }

private:
    void flush(std::vector<ClockEvent>* made);

    Authority& authority_;
    AckPolicy policy_;
    uint32_t timeout_;
    uint64_t now_ = 0;
    uint64_t nextId_ = 1;
    std::deque<PendingStep> pending_;
    std::function<void(const ClockStep&)> mirrorHook_;
};

} // namespace dtvr
