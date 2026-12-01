// SPDX-License-Identifier: GPL-3.0-only
// Little-endian field writing and bounded reading of the protocol (no SDL; used by
// protocol.cpp and protocol_state.cpp only).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace dtvr::wire {

inline void u8(std::vector<uint8_t>& o, uint8_t v) { o.push_back(v); }
inline void u16(std::vector<uint8_t>& o, uint16_t v) { o.push_back(uint8_t(v)); o.push_back(uint8_t(v >> 8)); }
inline void u32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back(uint8_t(v >> (8 * i))); }
inline void u64(std::vector<uint8_t>& o, uint64_t v) { for (int i = 0; i < 8; ++i) o.push_back(uint8_t(v >> (8 * i))); }
inline void i32(std::vector<uint8_t>& o, int32_t v) { u32(o, uint32_t(v)); }
inline void f64(std::vector<uint8_t>& o, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof bits);
    u64(o, bits);
}
inline void str(std::vector<uint8_t>& o, const std::string& s, size_t max) {
    if (s.size() > max) throw std::length_error("protocol: text too long");
    u16(o, uint16_t(s.size()));
    o.insert(o.end(), s.begin(), s.end());
}

// Reads fields in order; every read checks the remaining bytes and the value's bounds.
class Reader {
public:
    Reader(const uint8_t*& p, const uint8_t* end) : p_(p), end_(end) {}
    bool u8(uint8_t& v) { if (end_ - p_ < 1) return false; v = *p_++; return true; }
    bool u16(uint16_t& v) {
        if (end_ - p_ < 2) return false;
        v = uint16_t(p_[0] | p_[1] << 8);
        p_ += 2;
        return true;
    }
    bool u32(uint32_t& v) {
        if (end_ - p_ < 4) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) v |= uint32_t(p_[i]) << (8 * i);
        p_ += 4;
        return true;
    }
    bool u64(uint64_t& v) {
        if (end_ - p_ < 8) return false;
        v = 0;
        for (int i = 0; i < 8; ++i) v |= uint64_t(p_[i]) << (8 * i);
        p_ += 8;
        return true;
    }
    // A signed value in [lo, hi].
    template <class T> bool i32(T& out, int64_t lo, int64_t hi) {
        uint32_t u = 0;
        if (!u32(u)) return false;
        const int64_t v = int32_t(u);
        if (v < lo || v > hi) return false;
        out = T(v);
        return true;
    }
    template <class T> bool small(T& out, int64_t lo, int64_t hi) { // one byte, signed
        uint8_t u = 0;
        if (!u8(u)) return false;
        const int64_t v = int8_t(u);
        if (v < lo || v > hi) return false;
        out = T(v);
        return true;
    }
    bool flag(bool& b) {
        uint8_t u = 0;
        if (!u8(u) || u > 1) return false;
        b = u != 0;
        return true;
    }
    // A finite number with |value| <= limit.
    bool f64(double& v, double limit) {
        uint64_t bits = 0;
        if (!u64(bits)) return false;
        std::memcpy(&v, &bits, sizeof v);
        return v == v && v <= limit && v >= -limit;
    }
    bool str(std::string& s, size_t max) {
        uint16_t n = 0;
        if (!u16(n) || n > max || end_ - p_ < n) return false;
        s.assign(reinterpret_cast<const char*>(p_), n);
        p_ += n;
        return true;
    }
    bool count(size_t& n, size_t max) {
        uint32_t u = 0;
        if (!u32(u) || u > max) return false;
        n = u;
        return true;
    }

private:
    const uint8_t*& p_;
    const uint8_t* end_;
};

} // namespace dtvr::wire
