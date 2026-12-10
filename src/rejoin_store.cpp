// SPDX-License-Identifier: GPL-3.0-only
#include "rejoin_store.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace dtvr {

namespace {

constexpr const char* kMagic = "dtvr-rejoin 1";
constexpr size_t kMaxAddressBytes = 64;

std::string hex64(uint64_t v) {
    char buffer[17];
    std::snprintf(buffer, sizeof buffer, "%016llx", static_cast<unsigned long long>(v));
    return buffer;
}

bool parseHex64(const std::string& s, uint64_t& v) {
    if (s.size() != 16) return false;
    uint64_t out = 0;
    for (char c : s) {
        const int n = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (n < 0) return false;
        out = out << 4 | uint64_t(n);
    }
    v = out;
    return true;
}

bool parseDecimal(const std::string& s, int64_t lo, int64_t hi, int64_t& v) {
    if (s.empty() || s.size() > 19) return false;
    int64_t out = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        const int digit = c - '0';
        if (out > (INT64_MAX - digit) / 10) return false; // the next step would overflow
        out = out * 10 + digit;
    }
    if (out < lo || out > hi) return false;
    v = out;
    return true;
}

bool printableAddress(const std::string& s) {
    if (s.empty() || s.size() > kMaxAddressBytes) return false;
    for (char c : s)
        if (c <= 0x20 || c >= 0x7F) return false;
    return true;
}

// Temporary file (0600) in the same directory, then renamed over `path`.
bool writePrivate(const fs::path& path, const std::string& text, std::string& error) {
    const std::string temp = path.string() + ".tmp";
    ::unlink(temp.c_str()); // an orphan of an earlier write (or anything put there): never written through
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        error = "cannot write " + temp + " (" + std::strerror(errno) + ")";
        return false;
    }
    if (::fchmod(fd, 0600) != 0) { // whatever the umask
        error = "cannot write " + temp + " (" + std::strerror(errno) + ")";
        ::close(fd);
        ::unlink(temp.c_str());
        return false;
    }
    size_t done = 0;
    bool ok = true;
    while (ok && done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) ok = false;
        else done += size_t(n);
    }
    ok = ok && ::fsync(fd) == 0;
    ok = ::close(fd) == 0 && ok;
    if (!ok || std::rename(temp.c_str(), path.c_str()) != 0) {
        error = "cannot write " + path.string() + " (" + std::strerror(errno) + ")";
        ::unlink(temp.c_str());
        return false;
    }
    return true;
}

bool readSmall(const fs::path& path, std::string& text) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path, ec)) || ec) return false; // no link followed
    if (fs::file_size(path, ec) > RejoinStore::kMaxFileBytes || ec) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream o;
    o << in.rdbuf();
    text = o.str();
    return text.size() <= RejoinStore::kMaxFileBytes;
}

} // namespace

namespace rejoin_codec {

std::string encode(const RejoinRecord& r) {
    std::ostringstream o;
    o << kMagic << "\n"
      << "session " << hex64(r.credential.session) << "\n"
      << "slot " << r.credential.slot << "\n"
      << "token " << rejoinTokenHex(r.credential.token) << "\n"
      << "address " << r.address << "\n"
      << "port " << r.port << "\n"
      << "saved " << r.savedAt << "\n";
    return o.str();
}

bool decode(const std::string& text, RejoinRecord& record) {
    if (text.size() > RejoinStore::kMaxFileBytes) return false;
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size() && lines.size() <= 8) {
        const size_t end = text.find('\n', start);
        if (end == std::string::npos) return false; // every line ends with '\n'
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    if (lines.size() != 7 || start != text.size() || lines[0] != kMagic) return false;
    const auto value = [&](size_t i, const char* key, std::string& out) {
        const std::string prefix = std::string(key) + " ";
        if (lines[i].compare(0, prefix.size(), prefix) != 0) return false;
        out = lines[i].substr(prefix.size());
        return true;
    };
    RejoinRecord r;
    std::string session, slot, token, port, saved;
    int64_t n = 0;
    if (!value(1, "session", session) || !parseHex64(session, r.credential.session) || r.credential.session == 0)
        return false;
    if (!value(2, "slot", slot) || !parseDecimal(slot, 0, kRejoinSlots - 1, n)) return false;
    r.credential.slot = int(n);
    if (!value(3, "token", token) || token.size() != 32 || !parseRejoinToken(token, r.credential.token)) return false;
    if (rejoinTokenHex(r.credential.token) != token) return false; // lower case only
    if (!value(4, "address", r.address) || !printableAddress(r.address)) return false;
    if (!value(5, "port", port) || !parseDecimal(port, 1, 65535, n)) return false;
    r.port = uint16_t(n);
    if (!value(6, "saved", saved) || !parseDecimal(saved, 0, INT64_MAX, n)) return false;
    r.savedAt = n;
    record = r;
    return true;
}

} // namespace rejoin_codec

fs::path defaultRejoinDirectory() {
    // The XDG base directory rules: a relative XDG_DATA_HOME is ignored. Without an absolute
    // one or HOME there is no private place: empty (nothing is stored, never the working
    // directory).
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg && fs::path(xdg).is_absolute())
        return fs::path(xdg) / "dtvr-recomp" / "network";
    if (const char* home = std::getenv("HOME"); home && *home && fs::path(home).is_absolute())
        return fs::path(home) / ".local" / "share" / "dtvr-recomp" / "network";
    return {};
}

RejoinStore::RejoinStore(fs::path directory, int64_t now)
    : directory_(std::move(directory)), now_(now != 0 ? now : int64_t(std::time(nullptr))) {}

fs::path RejoinStore::fileOf(uint64_t session) const { return directory_ / ("session-" + hex64(session) + ".txt"); }

bool RejoinStore::save(const RejoinRecord& record, std::string& error) const {
    if (directory_.empty()) {
        error = "no data directory (HOME / XDG_DATA_HOME)";
        return false;
    }
    if (record.credential.session == 0 || !printableAddress(record.address) || record.port == 0
        || record.credential.slot < 0 || record.credential.slot >= kRejoinSlots) {
        error = "invalid rejoin record";
        return false;
    }
    std::error_code ec;
    fs::create_directories(directory_, ec);
    if (ec) {
        error = "cannot create " + directory_.string() + " (" + ec.message() + ")";
        return false;
    }
    fs::permissions(directory_, fs::perms::owner_all, fs::perm_options::replace, ec); // private session data
    if (!writePrivate(fileOf(record.credential.session), rejoin_codec::encode(record), error)) return false;
    std::vector<uint64_t> expired;
    const std::vector<RejoinRecord> all = scan(&expired);
    for (size_t i = kMaxRecords; i < all.size(); ++i) remove(all[i].credential.session);
    for (uint64_t session : expired) remove(session); // older than kMaxAgeSeconds
    return true;
}

std::vector<RejoinRecord> RejoinStore::records() const { return scan(nullptr); }

std::vector<RejoinRecord> RejoinStore::scan(std::vector<uint64_t>* expired) const {
    std::vector<RejoinRecord> out;
    if (directory_.empty()) return out;
    std::error_code ec;
    fs::directory_iterator it(directory_, ec);
    if (ec) return out;
    size_t seen = 0;
    for (; it != fs::directory_iterator() && seen < 4 * kMaxRecords; it.increment(ec)) { // bounded
        if (ec) break;
        const std::string name = it->path().filename().string();
        if (name.size() != 8 + 16 + 4 || name.compare(0, 8, "session-") != 0 || name.compare(24, 4, ".txt") != 0) continue;
        ++seen;
        std::string text;
        RejoinRecord r;
        if (!readSmall(it->path(), text) || !rejoin_codec::decode(text, r) || fileOf(r.credential.session) != it->path())
            continue;
        if (fresh(r)) out.push_back(r);
        else if (expired) expired->push_back(r.credential.session);
    }
    std::sort(out.begin(), out.end(), [](const RejoinRecord& a, const RejoinRecord& b) {
        return a.savedAt != b.savedAt ? a.savedAt > b.savedAt : a.credential.session > b.credential.session;
    });
    return out;
}

std::optional<RejoinRecord> RejoinStore::forSession(uint64_t session) const {
    std::string text;
    RejoinRecord r;
    if (session == 0 || directory_.empty() || !readSmall(fileOf(session), text) || !rejoin_codec::decode(text, r) || r.credential.session != session
        || !fresh(r))
        return std::nullopt;
    return r;
}

std::optional<RejoinRecord> RejoinStore::forAddress(const std::string& address, uint16_t port) const {
    for (const RejoinRecord& r : records())
        if (r.address == address && r.port == port) return r;
    return std::nullopt;
}

void RejoinStore::remove(uint64_t session) const {
    if (directory_.empty() || session == 0) return;
    std::error_code ec;
    fs::remove(fileOf(session), ec);
}

} // namespace dtvr
