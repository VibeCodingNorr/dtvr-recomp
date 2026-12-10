// SPDX-License-Identifier: GPL-3.0-only
#include "rejoin.hpp"

#include <random>

namespace dtvr {

RejoinToken randomRejoinToken() {
    std::random_device device; // the operating system's generator, not the game's
    RejoinToken t{};
    for (size_t i = 0; i < t.size(); i += 4) {
        const uint32_t v = device();
        for (size_t k = 0; k < 4; ++k) t[i + k] = uint8_t(v >> (8 * k));
    }
    return t;
}

uint64_t randomRejoinSession() {
    std::random_device device;
    uint64_t v = 0;
    while (v == 0) v = (uint64_t(device()) << 32) | device();
    return v;
}

bool rejoinTokensEqual(const RejoinToken& a, const RejoinToken& b) {
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff = uint8_t(diff | (a[i] ^ b[i]));
    return diff == 0;
}

std::string rejoinTokenHex(const RejoinToken& token) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (uint8_t b : token) {
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

bool parseRejoinToken(const std::string& hex, RejoinToken& token) {
    if (hex.size() != token.size() * 2) return false;
    const auto nibble = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    RejoinToken t{};
    for (size_t i = 0; i < t.size(); ++i) {
        const int hi = nibble(hex[2 * i]), lo = nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        t[i] = uint8_t(hi << 4 | lo);
    }
    token = t;
    return true;
}

std::string rejoinRefusalText(RejoinRefusal refusal, bool english) {
    switch (refusal) {
    case RejoinRefusal::None: return {};
    case RejoinRefusal::NoCredential: return english ? "The game has begun." : "Das Spiel hat begonnen.";
    case RejoinRefusal::WrongSession:
    case RejoinRefusal::WrongToken:
        return english ? "no driver of this game belongs to you" : "kein Fahrer dieses Spiels gehört dir";
    case RejoinRefusal::StillConnected:
        return english ? "your driver is still connected" : "dein Fahrer ist noch verbunden";
    case RejoinRefusal::GivenToComputer:
        return english ? "the host gave your driver to a computer" : "der Gastgeber hat deinen Fahrer einem Computer gegeben";
    case RejoinRefusal::GivenToHost:
        return english ? "the host drives your driver on" : "der Gastgeber fährt für dich weiter";
    }
    return {};
}

std::optional<RejoinCredential> RejoinTable::issue(int slot) {
    if (!valid(slot)) return std::nullopt;
    Slot& s = slots_[size_t(slot)];
    s.state = State::Playing;
    s.token = randomRejoinToken();
    return RejoinCredential{session_, slot, s.token};
}

void RejoinTable::lost(int slot) {
    if (valid(slot) && slots_[size_t(slot)].state == State::Playing) slots_[size_t(slot)].state = State::Lost;
}

void RejoinTable::handedOver(int slot, bool computer) {
    if (valid(slot) && slots_[size_t(slot)].state != State::None)
        slots_[size_t(slot)].state = computer ? State::GivenToComputer : State::GivenToHost;
}

void RejoinTable::rejoined(int slot) {
    if (valid(slot) && slots_[size_t(slot)].state == State::Lost) slots_[size_t(slot)].state = State::Playing;
}

int RejoinTable::lostCount() const {
    int n = 0;
    for (const Slot& s : slots_) n += s.state == State::Lost;
    return n;
}

RejoinTable::Verdict RejoinTable::judge(bool present, uint64_t session, const RejoinToken& token) const {
    if (!present) return {RejoinRefusal::NoCredential, -1};
    int match = -1;
    for (int i = 0; i < kRejoinSlots; ++i) { // every issued token, whatever matched before
        const Slot& s = slots_[size_t(i)];
        const bool equal = rejoinTokensEqual(s.token, token);
        if (s.state != State::None && equal && match < 0) match = i;
    }
    if (session != session_) return {RejoinRefusal::WrongSession, -1};
    if (match < 0) return {RejoinRefusal::WrongToken, -1};
    switch (slots_[size_t(match)].state) {
    case State::Lost: return {RejoinRefusal::None, match};
    case State::Playing: return {RejoinRefusal::StillConnected, -1};
    case State::GivenToComputer: return {RejoinRefusal::GivenToComputer, -1};
    case State::GivenToHost: return {RejoinRefusal::GivenToHost, -1};
    case State::None: break;
    }
    return {RejoinRefusal::WrongToken, -1};
}

} // namespace dtvr
