// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity2): a network client's year balance takes the host's voice
// device answers (seg1:3E64 / 4071) and makes the same passes with the same show master.
#include "balance_closing.hpp"
#include "balance_follow.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}
#define CHECK(x) check((x), #x)

// A voice device whose voices last `scale` times a base length; talks in the first third.
struct Device : BalancePlayers::Io {
    int pass = 0, start = 0, length = 0, scale = 1, asked = 0;
    void begin(int n) { start = pass; length = n * scale; }
    bool voicePlaying() override { ++asked; return pass - start < length; }
    bool talking() override { ++asked; return pass - start < length / 3 + (pass % 5 == 0 ? 1 : 0); }
    bool noHuman() override { return false; }
    void stopVoice() override { length = 0; }
    void playVoice(const std::string& name) override { begin(name.rfind("next_", 0) == 0 ? 50 : 30); }
    void playHebel() override { begin(70); }
    int announce(size_t index) override { return int(index % 4); }
};

std::vector<Game::BalanceEntry> entries() {
    return {{0, 0, true, 3}, {1, 1, false, 4}, {2, 2, true, 5}};
}

struct Frame {
    std::string name;
    int x, y;
    bool operator==(const Frame& o) const { return name == o.name && x == o.x && y == o.y; }
};

// The players' part, then the closing part, for `passes` passes; `host` follows when set.
std::vector<Frame> show(Device& d, BalanceProgress& own, const BalanceProgress* host, int passes, int clickAt) {
    BalancePlayers players;
    BalanceClosing closing;
    players.start(entries());
    bool closingPart = false;
    std::vector<Frame> frames;
    d.begin(40); // the opening voice
    for (d.pass = 0; d.pass < passes; ++d.pass) {
        if (host && !host->made(own.passes)) break; // no pass ahead of the host
        const bool click = host ? host->clickBefore(own.passes) : d.pass == clickAt;
        own.clicks.record(click);
        own.escapes.record(false);
        if (click && !closingPart) players.click();
        BalanceFollowIo io(d, own, host);
        if (!closingPart) {
            if (players.pass(io)) {
                closingPart = true;
                closing.start(io);
            }
        } else {
            closing.pass(io);
        }
        ++own.passes;
        const ShowRecord& m = closingPart ? closing.master() : players.master();
        frames.push_back({m.name(), m.x, m.y});
    }
    return frames;
}

} // namespace

int main() {
    // The host's own device; a client's device plays every voice twice as long.
    Device hostDevice, clientDevice;
    clientDevice.scale = 2;
    BalanceProgress hostRecord, alone, followed;
    const std::vector<Frame> host = show(hostDevice, hostRecord, nullptr, 900, 120);
    CHECK(hostRecord.passes == 900 && hostRecord.valid());
    CHECK(hostRecord.clickBefore(120) && !hostRecord.clickBefore(121));
    // Without the host's answers the client's show master stands differently.
    Device lone;
    lone.scale = 2;
    CHECK(show(lone, alone, nullptr, 900, 120) != host);
    // Following: the same frames pass by pass, the host's click included.
    const std::vector<Frame> client = show(clientDevice, followed, &hostRecord, 2000, -1);
    CHECK(client == host);
    CHECK(followed == hostRecord);
    // A follower behind the record's oldest answer asks its own device (AnnounceCalls).
    BalanceProgress partial = hostRecord;
    partial.talk.base = partial.talk.calls - 1;
    partial.talk.baseValue = false;
    partial.talk.toggles.clear();
    Device own;
    BalanceProgress mine;
    const int before = own.asked;
    show(own, mine, &partial, 10, -1);
    CHECK(own.asked > before);
    // No pass before the host's first one.
    BalanceProgress none, waiting;
    Device idle;
    CHECK(show(idle, waiting, &none, 10, -1).empty() && waiting.passes == 0);

    if (failures) std::fprintf(stderr, "%d Fehler\n", failures);
    else std::puts("balance_follow_test: OK");
    return failures != 0;
}
