// SPDX-License-Identifier: GPL-3.0-only
#include "host_clock.hpp"

namespace dtvr {

int HostClock::waitsFor(const Authority& authority, ClockKind kind) {
    switch (kind) {
    case ClockKind::FinishSpin:      // the slot window closes on the player's key (seg2:6B08)
    case ClockKind::SettleLastField: // his drawn vehicle reaches its last field (seg2:1CB0)
    case ClockKind::FlightReturn:    // the balloon has set him down (seg3:3302)
    case ClockKind::AutoEndTurn:     // the windows of his stop are closed (seg2:1618)
    case ClockKind::RisikoTick: {    // his light loop's wait passed (seg7:68C5): his presses
                                     // before it count (user decision 2026-12-02, his screen)
        const Game& g = authority.game();
        const int slot = Authority::actingSlot(g);
        if (slot < 0 || slot >= kPlayerSlots || g.isComputer(slot)) return kHostClient;
        const SlotControl& c = authority.control(slot);
        return c.controller == Controller::RemoteHuman ? c.client : kHostClient;
    }
    default:
        return kHostClient;
    }
}

HostClock::Proposal HostClock::propose(const ClockStep& step) {
    Proposal p;
    if (policy_ == AckPolicy::Mirror) { // the client's window: the host makes the step
        if (mirrorHook_) mirrorHook_(step);
        return p;
    }
    const int client = policy_ == AckPolicy::Local ? kHostClient : waitsFor(authority_, step.kind);
    if (client == kHostClient && pending_.empty()) {
        p.made = true;
        p.event = authority_.clock(step);
        return p;
    }
    for (const PendingStep& q : pending_)
        if (q.step.kind == step.kind && q.step.call == step.call && q.step.a == step.a && q.step.b == step.b) {
            p.pending = q.id;
            return p;
        }
    PendingStep q;
    q.id = nextId_++;
    q.step = step;
    q.client = client;
    q.since = now_;
    q.revision = authority_.revision();
    q.done = client == kHostClient; // behind a waiting step: made right after it
    pending_.push_back(q);
    p.pending = q.id;
    return p;
}

bool HostClock::presentationDone(const PresentationDone& ack, std::vector<ClockEvent>* made) {
    for (PendingStep& q : pending_)
        if (q.id == ack.pending) {
            if (q.client != ack.client) return false;
            q.done = true;
            flush(made);
            return true;
        }
    return false;
}

std::vector<ClockEvent> HostClock::advance(uint32_t ms) {
    now_ += ms;
    std::vector<ClockEvent> made;
    flush(&made);
    return made;
}

void HostClock::release(int client) {
    for (PendingStep& q : pending_)
        if (q.client == client) q.done = true;
}

void HostClock::retarget(int client, int to) {
    for (PendingStep& q : pending_)
        if (q.client == client && !q.done) q.client = to;
}

bool HostClock::applies(const Game& game, const ClockStep& step) {
    switch (step.kind) {
    case ClockKind::FinishSpin: return game.spinPending();
    case ClockKind::SettleLastField: return game.lastFieldPending();
    case ClockKind::FlightReturn: return game.flightReturnPending();
    // seg2:1618: nextPlayer only after the forced sale's window (seg1:4E39 / 5748), which
    // ends it with its own EndTurn: no AutoEndTurn while it stands.
    case ClockKind::AutoEndTurn: return game.phase() == Game::Phase::Arrived && !game.forcedSale();
    default: return true;
    }
}

void HostClock::flush(std::vector<ClockEvent>* made) {
    while (!pending_.empty()) {
        const PendingStep& q = pending_.front();
        if (!applies(authority_.game(), q.step)) { // left meanwhile: dropped, not made
            pending_.pop_front();
            continue;
        }
        if (!q.done) break;
        const ClockEvent e = authority_.clock(q.step);
        pending_.pop_front();
        if (made) made->push_back(e);
    }
}

} // namespace dtvr
