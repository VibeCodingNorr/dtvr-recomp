// SPDX-License-Identifier: GPL-3.0-only
// RECOMP ADDITION (user decision 2026-12-09, modernisation point 2; docs/architecture.md
// "Network game: rejoining after a lost connection"): the credential a network player gets
// for his driver when the host starts the game, and the host's table that decides whether a
// joiner of a running game gets a lost driver back. No SDL, no rule of rally.exe (one screen
// has nobody to rejoin).
//
// A credential is the host session's random id and a random 128-bit token per driver, drawn
// from std::random_device (never from the game's generator, whose draws decide the game).
// The token never leaves the joiner's machine again after the start: to rejoin he answers the
// running host's random challenge (a nonce per connection) with HMAC-SHA256(token, nonce ||
// session || driver), which the host checks in constant time. A host that only claims the
// session (its id is public in the LAN answer) learns an answer to its own nonce, useless
// for any other connection. Nothing here writes a token or a proof to a log.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace dtvr {

constexpr int kRejoinSlots = 8;
using RejoinToken = std::array<uint8_t, 16>;
using RejoinNonce = std::array<uint8_t, 32>; // the host's challenge, one per connection
using RejoinProof = std::array<uint8_t, 32>; // HMAC-SHA256, the joiner's answer

struct RejoinCredential {
    uint64_t session = 0; // the host's network game (random, not 0)
    int slot = -1;        // the driver (0-7)
    RejoinToken token{};
};

// Fresh random values (std::random_device); a session id is never 0.
RejoinToken randomRejoinToken();
uint64_t randomRejoinSession();
RejoinNonce randomRejoinNonce();
// HMAC-SHA256 under `token` of the nonce, the session (8 bytes, little-endian) and the
// driver (1 byte).
RejoinProof rejoinProof(const RejoinToken& token, const RejoinNonce& nonce, uint64_t session, int slot);
bool rejoinProofsEqual(const RejoinProof& a, const RejoinProof& b); // constant time
// Equal in constant time (no early exit on the first differing byte).
bool rejoinTokensEqual(const RejoinToken& a, const RejoinToken& b);
// Lower-case hex of the 16 bytes and back (exactly 32 hex digits).
std::string rejoinTokenHex(const RejoinToken& token);
bool parseRejoinToken(const std::string& hex, RejoinToken& token);

// Why a rejoin was refused (or None).
enum class RejoinRefusal : uint8_t {
    None,
    NoCredential,    // a plain join of a running game
    WrongSession,    // the credential of another game (the joiner sees it in the challenge)
    WrongToken,      // no driver of this game has that token
    StillConnected,  // the driver's connection is still there
    GivenToComputer, // the host gave the driver to a computer (docs: no network player's any more)
    GivenToHost,     // the host drives it on
};
// The refusal's text for the joiner (German or English); empty for None.
std::string rejoinRefusalText(RejoinRefusal refusal, bool english);

// The host's side: one token per network player's driver of this game.
class RejoinTable {
public:
    enum class State : uint8_t { None, Playing, Lost, GivenToComputer, GivenToHost };
    explicit RejoinTable(uint64_t session = randomRejoinSession()) : session_(session) {}
    uint64_t session() const { return session_; }
    // A network player's driver at the start: a fresh token (Playing). Out of range: none.
    std::optional<RejoinCredential> issue(int slot);
    State state(int slot) const { return valid(slot) ? slots_[size_t(slot)].state : State::None; }
    // The driver's connection is gone (Playing -> Lost).
    void lost(int slot);
    // The host's answer to the pause: the driver is no network player's any more.
    void handedOver(int slot, bool computer);
    // A rejoin was accepted (Lost -> Playing); the token stays valid for a later one.
    void rejoined(int slot);
    struct Verdict {
        RejoinRefusal refusal = RejoinRefusal::NoCredential;
        int slot = -1; // accepted: the lost driver
        bool accepted() const { return refusal == RejoinRefusal::None; }
    };
    // A joiner's answer to `nonce` for `slot`. The proof is compared in constant time (and
    // computed for a driver without a token as well), then the driver's state decides.
    Verdict prove(int slot, const RejoinNonce& nonce, const RejoinProof& proof) const;
    int lostCount() const;

private:
    static bool valid(int slot) { return slot >= 0 && slot < kRejoinSlots; }
    struct Slot {
        State state = State::None;
        RejoinToken token{};
    };
    uint64_t session_;
    std::array<Slot, kRejoinSlots> slots_{};
};

} // namespace dtvr
