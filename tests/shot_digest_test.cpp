// SPDX-License-Identifier: GPL-3.0-only
// Tests for the screenshot digest of --shot-every and the --shot-bmp / --shot-only choices
// (developer aid, recomp; src/shot_digest.hpp).
#include "shot_digest.hpp"

#include <cstdio>
#include <sstream>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr int kW = 40, kH = 30;
const ScreenRect kMap{4, 4, 20, 20};
const ScreenRect kPanel{26, 0, 14, 30};

std::vector<uint32_t> picture() {
    std::vector<uint32_t> p(size_t(kW) * kH);
    for (size_t i = 0; i < p.size(); ++i) p[i] = 0xFF000000u | uint32_t(i * 2654435761u & 0xFFFFFFu);
    return p;
}

ShotDigest digest(const std::vector<uint32_t>& p) { return digestPixels(p.data(), kW, kH, kW * 4, kMap, kPanel); }

bool same(const ShotDigest& a, const ShotDigest& b) {
    return a.all == b.all && a.map == b.map && a.panel == b.panel && a.other == b.other;
}

} // namespace

int main() {
    const std::vector<uint32_t> base = picture();
    const ShotDigest d0 = digest(base);
    CHECK(same(d0, digest(base))); // deterministic
    { // a fixed value: the digest is defined by the pixels alone (any platform, any run)
        const std::vector<uint32_t> one(1, 0xFF123456u);
        const ShotDigest d = digestPixels(one.data(), 1, 1, 4, {}, {});
        CHECK(d.all == ((0xCBF29CE484222325ull ^ 0x123456ull) * 0x100000001B3ull));
        CHECK(d.other == d.all && d.map == 0xCBF29CE484222325ull && d.panel == d.map);
    }
    { // the alpha byte is not part of the picture's content
        std::vector<uint32_t> p = base;
        p[5] &= 0x00FFFFFFu;
        CHECK(same(d0, digest(p)));
    }
    { // one map pixel: all and map change, panel and other stay
        std::vector<uint32_t> p = base;
        p[size_t(10) * kW + 10] ^= 1;
        const ShotDigest d = digest(p);
        CHECK(d.all != d0.all && d.map != d0.map && d.panel == d0.panel && d.other == d0.other);
    }
    { // one panel pixel
        std::vector<uint32_t> p = base;
        p[size_t(29) * kW + 39] ^= 0x10000;
        const ShotDigest d = digest(p);
        CHECK(d.all != d0.all && d.map == d0.map && d.panel != d0.panel && d.other == d0.other);
    }
    { // one pixel outside both (left of the map; right edge of the map is exclusive)
        std::vector<uint32_t> p = base;
        p[size_t(2) * kW + 24] ^= 0x100;
        const ShotDigest d = digest(p);
        CHECK(d.all != d0.all && d.map == d0.map && d.panel == d0.panel && d.other != d0.other);
    }
    { // swapped pixels are a different picture
        std::vector<uint32_t> p = base;
        std::swap(p[0], p[1]);
        CHECK(digest(p).all != d0.all && digest(p).other != d0.other);
    }
    { // the pitch: padding bytes after a row are not read
        std::vector<uint32_t> padded(size_t(kW + 3) * kH, 0xDEADBEEFu);
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x) padded[size_t(y) * (kW + 3) + size_t(x)] = base[size_t(y) * kW + size_t(x)];
        CHECK(same(d0, digestPixels(padded.data(), kW, kH, (kW + 3) * 4, kMap, kPanel)));
    }
    { // regions outside the picture are clipped; nothing to read is no crash
        const ShotDigest d = digestPixels(base.data(), kW, kH, kW * 4, {-10, -10, 100, 100}, {});
        CHECK(d.map == d.all && d.other == 0xCBF29CE484222325ull);
        CHECK(digestPixels(nullptr, 0, 0, 0, kMap, kPanel).all == 0xCBF29CE484222325ull);
    }
    { // regions of a layout, scaled to the output
        ScreenLayout layout = layoutForCanvas(1024);
        ScreenRect map, panel;
        digestRegions(layout, 1024, 768, map, panel);
        CHECK(map.x == layout.map.x && map.w == layout.map.w && map.h == layout.map.h);
        CHECK(panel.x == layout.map.x + layout.map.w && panel.x + panel.w == 1024 && panel.y == 0 && panel.h == 768);
        digestRegions(layout, 2048, 1536, map, panel);
        CHECK(map.x == 2 * layout.map.x && map.w == 2 * layout.map.w && panel.x + panel.w == 2048);
    }
    CHECK(formatDigest(ShotDigest{1, 0xABCDEFull, 0, ~0ull}) ==
          "shot=0000000000000001\nshotmap=0000000000abcdef\nshotpanel=0000000000000000\nshotother=ffffffffffffffff\n");
    {
        ShotBmp m = ShotBmp::Listed;
        CHECK(parseShotBmp("never", m) && m == ShotBmp::Never);
        CHECK(parseShotBmp("always", m) && m == ShotBmp::Always);
        CHECK(!parseShotBmp("mismatch", m) && m == ShotBmp::Always);
    }
    {
        std::set<long long> n;
        std::string error;
        std::istringstream in("12 13,14\n# comment 99\n 1000001 # tail 7\n\n");
        CHECK(readShotList(in, n, error) && n == std::set<long long>({12, 13, 14, 1000001}));
        std::set<long long> bad;
        std::istringstream wrong("12\nhost-13\n");
        CHECK(!readShotList(wrong, bad, error) && error.find("line 2") == 0);
        std::istringstream neg("-4\n");
        CHECK(!readShotList(neg, bad, error));
        std::istringstream big("123456789012345678901\n");
        CHECK(!readShotList(big, bad, error));
        std::istringstream glued("12x\n");
        CHECK(!readShotList(glued, bad, error));
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
