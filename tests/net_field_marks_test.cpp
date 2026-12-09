// SPDX-License-Identifier: GPL-3.0-only
// RECOMP (round mp-net-parity9): a network client that takes several host frames at once
// (NetClientSession::catchUp) still learns from which host frame's drive every state was
// driven (FieldMark): a state of a frame's first part from the frame before's time, one of
// its input part from the frame's own. Over loopback, one host and one client.
#include "net_session.hpp"

#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 1;

Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? uint16_t(3) : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 1000 * i);
            t.entries[size_t(e)].words = {uint16_t(4 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 3);
    g.setRandomEvents(false);
    Authority au(g, kSession);
    HostClock clock(au, AckPolicy::Local);
    NetOptions options;
    std::string error;
    auto hostNet = NetTransport::host("127.0.0.1", 0, options, error);
    CHECK(hostNet != nullptr);
    if (!hostNet) return 1;
    auto clientNet = NetTransport::connect("127.0.0.1", hostNet->port(), options, error);
    int peer = -1;
    std::vector<NetEvent> events;
    for (int i = 0; i < 3000 && peer < 0; ++i) {
        hostNet->poll(events);
        for (const NetEvent& e : events)
            if (e.kind == NetEvent::Kind::Connected) peer = e.peer;
        events.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (int i = 0; i < 3000; ++i) { // the client's Connected event
        clientNet->poll(events);
        if (!events.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(peer >= 0 && au.assignRemote(1, peer));
    NetClientSession client(*clientNet, peer, 1, board, towns);
    Game mirror(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 1);
    client.setMirror(&mirror);
    uint32_t clientNow = 0; // the client's clock: stands while the host's frames arrive
    client.setClock([&clientNow] { return clientNow; });
    NetHostSession host(*hostNet, au, clock, g, board, towns, {{peer, 1}});
    host.setPublishInterval(0); // every change goes out in the part it was made in

    uint64_t id = 0;
    auto act = [&](CommandKind kind, int a = 0) { // the host's own human, slot 0
        Command c;
        c.session = kSession;
        c.id = ++id;
        c.expectedRevision = au.revision();
        c.client = kHostClient;
        c.slot = 0;
        c.kind = kind;
        c.a = a;
        const CommandResult r = au.submit(c);
        CHECK(r.accepted);
    };
    const int start = g.playerField(0);
    // Host frame 1 (1000 ms): the roll in its input part.
    host.beginFrame(1000, 1000, 0);
    host.update();
    act(CommandKind::Roll);
    CHECK(g.phase() == Game::Phase::Move);
    host.beginEvents();
    // Host frame 2 (1100 ms): a step in its first part (a network player's command would come
    // here), driven by this frame's drive from 1000.
    host.beginFrame(1100, 1100, 0);
    act(CommandKind::Step, int(Direction::Right));
    const int first = g.playerField(0);
    host.update();
    host.beginEvents();
    // Host frame 3 (1200 ms): a step in its input part, driven from 1200 by the next frame.
    host.beginFrame(1200, 1200, 0);
    host.update();
    act(CommandKind::Step, int(Direction::Right));
    const int second = g.playerField(0);
    host.beginEvents();
    host.beginFrame(1300, 1300, 0);
    host.update();
    CHECK(first != start && second != first);
    // The client was away: all four frames are due at once (its clock, no offset yet).
    std::vector<FieldMark> marks;
    for (int i = 0; i < 3000 && !(client.frame() && client.frame()->hostMs == 1300); ++i) {
        if (i == 200) clientNow = 1000; // back: every frame is due at once
        client.update();
        client.drainEvents();
        for (const FieldMark& m : client.takeFieldMarks()) marks.push_back(m);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(client.frame() && client.frame()->hostMs == 1300);
    const std::vector<FieldStep> steps = fieldSteps(marks, 0, start, second);
    CHECK(steps.size() == 2);
    if (steps.size() == 2) {
        CHECK(steps[0].from == start && steps[0].to == first && steps[0].since == 1000);
        CHECK(steps[1].from == first && steps[1].to == second && steps[1].since == 1200);
    }
    CHECK(client.takeFieldMarks().empty()); // taken
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
