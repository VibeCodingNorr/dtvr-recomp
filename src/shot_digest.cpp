// SPDX-License-Identifier: GPL-3.0-only
#include "shot_digest.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace dtvr {

namespace {

constexpr uint64_t kOffset = 0xCBF29CE484222325ull; // FNV-1a 64 basis and prime, applied to
constexpr uint64_t kPrime = 0x100000001B3ull;       // one 24-bit RGB value per step

struct Span { int from = 0, to = 0; }; // [from, to) of a row, empty when from >= to

Span rowSpan(const ScreenRect& r, int y, int width) {
    if (y < r.y || y >= r.y + r.h) return {};
    return {std::max(0, r.x), std::min(width, r.x + r.w)};
}

void mix(uint64_t& h, uint32_t pixel) { h = (h ^ (pixel & 0xFFFFFFu)) * kPrime; }

} // namespace

ShotDigest digestPixels(const uint32_t* pixels, int width, int height, int pitch, const ScreenRect& map,
                        const ScreenRect& panel) {
    ShotDigest d{kOffset, kOffset, kOffset, kOffset};
    if (!pixels || width <= 0 || height <= 0) return d;
    const auto* bytes = reinterpret_cast<const unsigned char*>(pixels);
    for (int y = 0; y < height; ++y) {
        const auto* row = reinterpret_cast<const uint32_t*>(bytes + size_t(y) * size_t(pitch));
        const Span m = rowSpan(map, y, width), p = rowSpan(panel, y, width);
        for (int x = 0; x < width; ++x) {
            const uint32_t v = row[x];
            mix(d.all, v);
            if (x >= m.from && x < m.to) mix(d.map, v);
            else if (x >= p.from && x < p.to) mix(d.panel, v);
            else mix(d.other, v);
        }
    }
    return d;
}

void digestRegions(const ScreenLayout& layout, int outWidth, int outHeight, ScreenRect& map, ScreenRect& panel) {
    const int w = std::max(1, layout.width), h = std::max(1, layout.height);
    auto sx = [&](int x) { return int(int64_t(x) * outWidth / w); };
    auto sy = [&](int y) { return int(int64_t(y) * outHeight / h); };
    const ScreenRect& m = layout.map;
    map = {sx(m.x), sy(m.y), sx(m.x + m.w) - sx(m.x), sy(m.y + m.h) - sy(m.y)};
    const int right = sx(m.x + m.w);
    panel = {right, 0, std::max(0, outWidth - right), outHeight};
}

std::string formatDigest(const ShotDigest& digest) {
    char buffer[160];
    std::snprintf(buffer, sizeof buffer, "shot=%016llx\nshotmap=%016llx\nshotpanel=%016llx\nshotother=%016llx\n",
                  static_cast<unsigned long long>(digest.all), static_cast<unsigned long long>(digest.map),
                  static_cast<unsigned long long>(digest.panel), static_cast<unsigned long long>(digest.other));
    return buffer;
}

bool parseShotBmp(const std::string& text, ShotBmp& mode) {
    if (text == "always") mode = ShotBmp::Always;
    else if (text == "never") mode = ShotBmp::Never;
    else return false;
    return true;
}

bool readShotList(std::istream& in, std::set<long long>& numbers, std::string& error) {
    std::string line;
    for (int lineNo = 1; std::getline(in, line); ++lineNo) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        size_t i = 0;
        while (i < line.size()) {
            const unsigned char c = static_cast<unsigned char>(line[i]);
            if (std::isspace(c) || c == ',') { ++i; continue; }
            if (!std::isdigit(c)) {
                error = "line " + std::to_string(lineNo) + ": not a number";
                return false;
            }
            long long n = 0;
            for (; i < line.size() && std::isdigit(static_cast<unsigned char>(line[i])); ++i) {
                if (n > 99999999999LL) {
                    error = "line " + std::to_string(lineNo) + ": number too large";
                    return false;
                }
                n = n * 10 + (line[i] - '0');
            }
            if (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])) && line[i] != ',') {
                error = "line " + std::to_string(lineNo) + ": not a number";
                return false;
            }
            numbers.insert(n);
        }
    }
    return true;
}

} // namespace dtvr
