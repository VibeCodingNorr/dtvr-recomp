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
        own.ends.record(false);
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

// The effect of BILANZ's input as BalanceView handles it (seg8:99AC..99DC, 925C, 984E /
// 986C): a click in the players' part sets DS:8D5C, the first Escape leaves it (the click
// pending ends the show after the next pass), any input in the closing part ends the show.
struct InputModel {
    bool closing = false, pending = false, endAfterPass = false, done = false;
    BalanceInput marks;
    void click() {
        if (done) return;
        marks.clicked();
        if (closing) done = true;
        else pending = true;
    }
    void escape() {
        if (done) return;
        marks.escaped(closing);
        if (closing) { done = true; return; }
        endAfterPass = pending;
        closing = true;
    }
    bool operator==(const InputModel& o) const {
        return closing == o.closing && pending == o.pending && endAfterPass == o.endAfterPass && done == o.done;
    }
};

// The host's input sequence `keys` ('c' click, 'e' Escape) before pass 0 of a show that
// is in the closing part already when `closing`; a client replays the record.
bool replaysAlike(const std::string& keys, bool closing) {
    InputModel host, client;
    host.closing = client.closing = closing;
    for (char k : keys) (k == 'c') ? host.click() : host.escape();
    BalanceProgress record;
    host.marks.record(record);
    ++record.passes;
    replayBalanceInput(record, 0, [&] { client.click(); }, [&] { client.escape(); });
    return host == client;
}

} // namespace

int main() {
    // Round mp-net-parity3: the order of a pass's input survives the record (Escape then a
    // click ended the host's show; two flags made the client go on to the closing part).
    for (const char* keys : {"c", "e", "ce", "ec", "cec", "ece", "cc", "ee", "ccec", "eec"})
        for (bool closing : {false, true}) {
            if (!replaysAlike(keys, closing)) std::fprintf(stderr, "keys %s closing %d\n", keys, int(closing));
            CHECK(replaysAlike(keys, closing));
        }
    {
        InputModel twoFlags; // the old record: a click flag and an Escape flag, click first
        twoFlags.escape();
        twoFlags.click();
        CHECK(twoFlags.done); // Escape then a click: the host's show ended
        InputModel replayed;
        replayed.click();
        replayed.escape();
        CHECK(!replayed.done); // what the old replay order made of it
    }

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
