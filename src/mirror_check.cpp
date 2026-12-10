// SPDX-License-Identifier: GPL-3.0-only
#include "mirror_check.hpp"

#include <cstdio>

namespace dtvr {

uint64_t mirrorDigest(const std::string& text) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

namespace {
std::string hex(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}
} // namespace

MirrorCheck::Verdict MirrorCheck::check(uint64_t hostRevision, uint64_t hostDigest, uint64_t mirrorRevision,
                                        const std::function<uint64_t()>& own) {
    if (hostRevision != mirrorRevision) { // a newer mirror is here (or none yet): nothing to compare
        ++skipped_;
        return Verdict::Skipped;
    }
    ++checked_;
    const uint64_t mine = own();
    const std::string at = " at revision " + std::to_string(hostRevision);
    if (mine == hostDigest) {
        if (resynced_) log("desync: mirror equal to the host's again" + at);
        resynced_ = false;
        streak_ = 0;
        gaveUp_ = false;
        return Verdict::Match;
    }
    ++mismatches_;
    ++streak_;
    if (!gaveUp_) log("desync: mirror differs" + at + " (host " + hex(hostDigest) + ", mirror " + hex(mine) + ")");
    if (requested_) return Verdict::Mismatch; // the requested mirror has not come yet
    if (streak_ > kMaxResyncs) {
        if (!gaveUp_) log("desync: still different after " + std::to_string(kMaxResyncs) + " resyncs, no further request");
        gaveUp_ = true;
        return Verdict::GaveUp;
    }
    ++resyncs_;
    requested_ = true;
    resynced_ = true;
    log("desync: resync " + std::to_string(streak_) + "/" + std::to_string(kMaxResyncs) + " requested" + at);
    return Verdict::Resync;
}

void MirrorCheck::log(std::string line) {
    if (log_.size() >= kMaxLog) log_.erase(log_.begin());
    log_.push_back(std::move(line));
}

std::vector<std::string> MirrorCheck::takeLog() {
    std::vector<std::string> out;
    out.swap(log_);
    return out;
}

} // namespace dtvr
