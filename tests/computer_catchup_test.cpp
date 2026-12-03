// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (network client): a client's window pulls a computer's window steps forward to the
// host's count (computer_catchup.hpp) — the loop's bounds, and a card shop plan (seg3:4266)
// whose client replay lags the host's: it makes every step the host made at once, in the
// host's order.
#include "computer_catchup.hpp"
#include "shop_replay.hpp"

#include <cstdio>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void bounds() {
    { // Behind by five, one step a pass: all five in one call.
        uint32_t done = 3;
        int passes = 0;
        const uint32_t made = catchUpComputerOps(done, 8, [] { return true; }, [&] { ++passes; if (done < 8) ++done; });
        CHECK(made == 5 && done == 8 && passes == 5);
    }
    { // Not behind: no pass.
        uint32_t done = 4;
        int passes = 0;
        CHECK(catchUpComputerOps(done, 4, [] { return true; }, [&] { ++passes; }) == 0);
        CHECK(passes == 0);
    }
    { // A window this client has not shown yet: two passes without a step end it.
        uint32_t done = 0;
        int passes = 0;
        CHECK(catchUpComputerOps(done, 3, [] { return true; }, [&] { ++passes; }) == 0);
        CHECK(passes == 2 && done == 0);
    }
    { // A pass that only starts a replay (no step) does not end the catch-up.
        uint32_t done = 0;
        bool started = false;
        const uint32_t made = catchUpComputerOps(done, 4, [] { return true; }, [&] {
            if (!started) started = true;
            else ++done;
        });
        CHECK(made == 4 && done == 4);
    }
    { // A window that must come first (the computer's ONFIELD) stops it before any pass.
        uint32_t done = 0;
        int passes = 0;
        CHECK(catchUpComputerOps(done, 3, [] { return false; }, [&] { ++passes; ++done; }) == 0);
        CHECK(passes == 0);
    }
    { // Bounded by the limit.
        uint32_t done = 0;
        CHECK(catchUpComputerOps(done, 1000, [] { return true; }, [&] { ++done; }, 10) == 10);
        CHECK(done == 10);
    }
}

namespace {

// The shop's answer to the keys (as tests/computer_shop_test.cpp).
struct Shop {
    CardShopState s;
    void key(const CardShopOp& op) {
        if (op.kind == CardShopOp::Back) s.modeOpen = false;
        if (op.kind == CardShopOp::Header) { s.modeOpen = true; s.activeChoice = op.value; }
    }
};

bool sameOp(const CardShopOp& a, const CardShopOp& b) { return a.kind == b.kind && a.value == b.value; }

} // namespace

// The host's window plays a sale and a purchase on its clock until 1200 ms; the client's
// window showed the shop only at 1100 ms (or stood behind its Escape menu). In its next
// frame it makes every step the host has made, each on the shop state the one before left,
// the keys in the host's order, and none beyond the host's count.
static void lagging_shop() {
    const std::vector<CardShopReplay::Entry> plan = {{1, 30}, {0, 22}};
    ReplayTiming t;
    CardShopReplay host;
    Shop hostShop;
    host.start(plan, t, 0);
    std::vector<CardShopOp> hostOps;
    for (uint32_t now = 0; now <= 1200 && host.active(); now += 20) {
        hostShop.s.entryIndex = 2;
        const CardShopOp op = host.poll(now, hostShop.s);
        if (op.kind == CardShopOp::None) continue;
        hostOps.push_back(op);
        hostShop.key(op);
    }
    const uint32_t hostCount = uint32_t(hostOps.size());
    CHECK(hostCount >= 3); // several steps ahead
    CHECK(host.active());  // and not finished: the client must not run past it

    CardShopReplay client;
    Shop clientShop;
    std::vector<CardShopOp> clientOps;
    uint32_t done = 0;
    const uint32_t now = 1100;
    client.start(plan, t, now);
    // One pass as GameWindow::updateComputerShop at a client: only when the host is ahead,
    // the wait before a step the host has made is over here too.
    const auto pass = [&] {
        if (done >= hostCount) return;
        clientShop.s.entryIndex = 2;
        CardShopOp op = client.poll(now, clientShop.s);
        for (int i = 0; op.kind == CardShopOp::None && done < hostCount && i < 8; ++i) {
            client.expireWait();
            op = client.poll(now, clientShop.s);
        }
        if (op.kind == CardShopOp::None) return;
        ++done;
        clientOps.push_back(op);
        clientShop.key(op);
    };
    const uint32_t made = catchUpComputerOps(done, hostCount, [] { return true; }, pass);
    CHECK(made == hostCount && done == hostCount);
    CHECK(clientOps.size() == hostOps.size());
    for (size_t i = 0; i < clientOps.size() && i < hostOps.size(); ++i) CHECK(sameOp(clientOps[i], hostOps[i]));
    CHECK(clientShop.s.modeOpen == hostShop.s.modeOpen && clientShop.s.activeChoice == hostShop.s.activeChoice);
    // Without the catch-up the same frame makes one step only.
    CardShopReplay single;
    Shop singleShop;
    single.start(plan, t, now);
    uint32_t singleDone = 0;
    singleShop.s.entryIndex = 2;
    CardShopOp op = single.poll(now, singleShop.s);
    for (int i = 0; op.kind == CardShopOp::None && i < 8; ++i) {
        single.expireWait();
        op = single.poll(now, singleShop.s);
    }
    if (op.kind != CardShopOp::None) ++singleDone;
    CHECK(singleDone == 1);
}

int main() {
    bounds();
    lagging_shop();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
