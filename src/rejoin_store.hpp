// SPDX-License-Identifier: GPL-3.0-only
// RECOMP ADDITION (docs/architecture.md "Network game: rejoining after a lost connection"):
// the joiner's local store of his rejoin credentials (rejoin.hpp), one small file per host
// session in $XDG_DATA_HOME/dtvr-recomp/network (else ~/.local/share/dtvr-recomp/network),
// written atomically with the owner's permissions only (0600). No SDL. The token is private
// session data: it never leaves this directory except in the Hello to the host it came from.
#pragma once

#include "rejoin.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dtvr {

struct RejoinRecord {
    RejoinCredential credential;
    std::string address; // the host as it was joined (numeric or typed), at most 64 bytes
    uint16_t port = 0;
    int64_t savedAt = 0; // seconds since the epoch (the newest wins, the oldest are pruned)
};

namespace rejoin_codec {
std::string encode(const RejoinRecord& record);
// Exactly the format encode writes (version 1, every line once, bounded fields); false otherwise.
bool decode(const std::string& text, RejoinRecord& record);
} // namespace rejoin_codec

std::filesystem::path defaultRejoinDirectory();

class RejoinStore {
public:
    static constexpr size_t kMaxRecords = 16;      // the newest are kept
    static constexpr size_t kMaxFileBytes = 1024;  // a record is about 160 bytes
    // A record older than this is not read (and goes at the next save): a lost game is
    // rejoined within the evening, not weeks later. 7 days.
    static constexpr int64_t kMaxAgeSeconds = 7 * 24 * 60 * 60;
    // `now`: seconds since the epoch the ages are measured at (0: the current time).
    explicit RejoinStore(std::filesystem::path directory = defaultRejoinDirectory(), int64_t now = 0);
    // Writes (or replaces) the record of its session, then prunes to kMaxRecords.
    bool save(const RejoinRecord& record, std::string& error) const;
    // The record of a host session (a LAN game's answer names it).
    std::optional<RejoinRecord> forSession(uint64_t session) const;
    // The newest record for a host address and port (a typed address).
    std::optional<RejoinRecord> forAddress(const std::string& address, uint16_t port) const;
    void remove(uint64_t session) const;
    std::vector<RejoinRecord> records() const; // newest first, unreadable files skipped
    const std::filesystem::path& directory() const { return directory_; }

private:
    std::filesystem::path fileOf(uint64_t session) const;
    std::vector<RejoinRecord> scan(std::vector<uint64_t>* expired) const; // fresh ones; the others listed
    bool fresh(const RejoinRecord& r) const { return r.savedAt >= now_ - kMaxAgeSeconds; }
    std::filesystem::path directory_;
    int64_t now_;
};

} // namespace dtvr
