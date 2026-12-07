// SPDX-License-Identifier: GPL-3.0-only
// Dr. Drago's states at the frame starts of a network window waiting at a view point
// (src/drago_rewind.hpp, round mp-net-parity8): the frame start not after the owner's pass,
// only while nothing else of his changed.
#include "drago_rewind.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    const DragoRewindKey key{2, 1, 0, 0};
    DragoVehicle v;
    DragoTrailFeed feed;
    { // none recorded: nothing to go back to
        DragoRewind r;
        CHECK(r.empty() && r.find(10, key) == nullptr);
    }
    { // the last frame start not after the pass
        DragoRewind r;
        DragoTrailFeed a, b, c;
        a.queue(1, 0);
        b.queue(2, 0), b.queue(3, 1);
        r.record(100, v, a, key);
        r.record(102, v, b, key);
        r.record(105, v, c, key);
        CHECK(r.find(99, key) == nullptr);       // before the wait was recorded
        CHECK(r.find(100, key)->firstPass == 100);
        CHECK(r.find(104, key)->firstPass == 102 && r.find(104, key)->feed.pending() == 2);
        CHECK(r.find(500, key)->firstPass == 105);
    }
    { // another holder, placement, form change or Hau ab since: not taken
        DragoRewind r;
        r.record(100, v, feed, key);
        CHECK(r.find(100, DragoRewindKey{1, 1, 0, 0}) == nullptr);
        CHECK(r.find(100, DragoRewindKey{2, 2, 0, 0}) == nullptr);
        CHECK(r.find(100, DragoRewindKey{2, 1, 1, 0}) == nullptr);
        CHECK(r.find(100, DragoRewindKey{2, 1, 0, 1}) == nullptr);
        CHECK(r.find(100, key) != nullptr);
    }
    { // a clock gone back starts afresh; the oldest go beyond kMaxFrames
        DragoRewind r;
        r.record(100, v, feed, key);
        r.record(90, v, feed, key);
        CHECK(r.find(89, key) == nullptr && r.find(100, key)->firstPass == 90); // the 100 is gone
        DragoRewind big;
        for (uint32_t i = 0; i < DragoRewind::kMaxFrames + 10; ++i) big.record(i, v, feed, key);
        CHECK(big.find(5, key) == nullptr && big.find(10, key) != nullptr);
        big.clear();
        CHECK(big.empty());
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
