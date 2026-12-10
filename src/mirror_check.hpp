// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (protocol 31; docs/architecture.md "Network game: desync check"): a client compares
// its mirror of the host's game with the host's checksum (no SDL, no I/O).
//
// The host sends each client, with its next frame after a mirror (MirrorMessage), the
// digest of that mirror's text (DigestMessage). The client hashes its own mirror the same way
// (SnapshotCodec::hash: the mirror's snapshot again, its queues left out) when it is still at
// that revision; a newer mirror makes the digest stale (skipped). A difference asks the host
// for the client's mirror again (SnapshotRequestMessage::resync), once until a mirror has
// come; after kMaxResyncs differences without a match in between the client stops asking
// (one log line) until a digest matches again, so a lasting difference never reloads for ever.
// Every difference, request and give-up goes to the log (stderr in the window), never to
// the player.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dtvr {

// The 64-bit FNV-1a steps over a mirror's text from the basis SnapshotCodec::hash has always used
// (1469598103934665603): the digest both sides compute.
uint64_t mirrorDigest(const std::string& text);

class MirrorCheck {
public:
    static constexpr int kMaxResyncs = 3;
    static constexpr size_t kMaxLog = 64; // lines kept until taken (the oldest dropped)
    enum class Verdict { Skipped, Match, Mismatch, Resync, GaveUp };
    // The host's digest of its mirror at `hostRevision`; `mirrorRevision` the client's mirror's,
    // `own` its digest (computed only when the revisions agree). Resync: ask the host now.
    Verdict check(uint64_t hostRevision, uint64_t hostDigest, uint64_t mirrorRevision,
                  const std::function<uint64_t()>& own);
    // A mirror of the host came (a requested one or a newer revision): a request is answered.
    void mirrorTaken() { requested_ = false; }

    uint64_t checked() const { return checked_; }
    uint64_t skipped() const { return skipped_; }
    uint64_t mismatches() const { return mismatches_; }
    uint64_t resyncs() const { return resyncs_; }
    bool gaveUp() const { return gaveUp_; }
    bool requested() const { return requested_; }
    std::vector<std::string> takeLog();

private:
    void log(std::string line);
    uint64_t checked_ = 0, skipped_ = 0, mismatches_ = 0, resyncs_ = 0;
    int streak_ = 0; // differences since the last match
    bool requested_ = false, gaveUp_ = false, resynced_ = false;
    std::vector<std::string> log_;
};

} // namespace dtvr
