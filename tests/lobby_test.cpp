// SPDX-License-Identifier: GPL-3.0-only
// Tests of the network lobby (src/lobby.hpp, src/lobby_screen.hpp, stage B3) over loopback:
// a joiner with another game data is refused with the reason, two joiners are confirmed
// (one refused by the host first), the host assigns slots and starts, a joiner who leaves
// frees his slot; the lobby window's rows, slot cycling, address editing and parsing.
#include "lobby_screen.hpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

uint32_t now() {
    return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Runs the host and the clients until `done` or the time is up.
bool pump(LobbyHost& host, const std::vector<LobbyClient*>& clients, const std::function<bool()>& done, int ms = 3000) {
    const uint32_t end = now() + uint32_t(ms);
    while (int32_t(now() - end) < 0) {
        host.update(now());
        for (LobbyClient* c : clients) c->update();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return done();
}

} // namespace

int main() {
    Board board;
    board.fields.resize(3);
    std::vector<Town> towns(1);
    towns[0].name = "London";
    std::array<std::string, kPlayerSlots> names;
    for (int s = 0; s < kPlayerSlots; ++s) names[size_t(s)] = "Fahrer" + std::to_string(s);
    const HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Gastgeber");
    std::string error;
    auto host = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
    CHECK(host != nullptr);
    if (!host) return 1;
    CHECK(host->slots()[0].kind == LobbySlotKind::HostHuman && host->slots()[1].kind == LobbySlotKind::Computer);

    // Another edition: refused with the reason, the connection ends.
    {
        auto other = LobbyClient::join("127.0.0.1", host->port(), ProtocolCodec::hello(board, towns, Edition::EnglishRetail, "x"),
                                       board, towns, error);
        CHECK(pump(*host, {other.get()}, [&] { return other->state() == LobbyClient::State::Refused; }));
        CHECK(other->reason().find("Ausgabe") != std::string::npos);
        const auto notes = host->takeNotes();
        CHECK(notes.size() == 1 && host->peers().empty());
    }
    // Two joiners: Anna is refused by the host's user, Bert and Carla are confirmed.
    HelloMessage anna = mine, bert = mine, carla = mine;
    anna.name = "Anna";
    bert.name = "Bert";
    carla.name = "Carla";
    auto a = LobbyClient::join("127.0.0.1", host->port(), anna, board, towns, error);
    auto b = LobbyClient::join("127.0.0.1", host->port(), bert, board, towns, error);
    auto c = LobbyClient::join("127.0.0.1", host->port(), carla, board, towns, error);
    auto waiting = [&] {
        int n = 0;
        for (const auto& p : host->peers()) n += p.state == LobbyHost::Peer::State::AwaitingApproval;
        return n == 3;
    };
    CHECK(pump(*host, {a.get(), b.get(), c.get()}, waiting));
    CHECK(host->takeNotes().size() == 3);
    LobbyScreen screen;
    screen.openHost();
    auto rows = screen.rows(host.get(), nullptr);
    int joiners = 0;
    for (const auto& r : rows) joiners += r.kind == LobbyScreen::Row::Kind::Joiner;
    CHECK(joiners == 3 && rows.size() == 1 + 8 + 3 + 2); // the name row, drivers, joiners, Start, Cancel
    CHECK(rows[0].kind == LobbyScreen::Row::Kind::Name);
    int peerOf[3] = {0, 0, 0};
    for (const auto& p : host->peers()) peerOf[p.name == "Anna" ? 0 : p.name == "Bert" ? 1 : 2] = p.peer;
    screen.setFocus(9); // the first joiner row
    const std::string first = screen.rows(host.get(), nullptr)[9].label;
    const int firstPeer = screen.rows(host.get(), nullptr)[9].index;
    (void)first;
    if (firstPeer == peerOf[0]) screen.input(LobbyScreen::Input::Erase, host.get(), nullptr, now()); // refuse Anna
    else CHECK(host->approve(peerOf[0], false, now()));
    CHECK(host->approve(peerOf[1], true, now()) && host->approve(peerOf[2], true, now()));
    CHECK(!host->approve(peerOf[1], true, now())); // only once
    CHECK(pump(*host, {a.get(), b.get(), c.get()}, [&] {
        return a->state() == LobbyClient::State::Refused && b->state() == LobbyClient::State::Joined
               && c->state() == LobbyClient::State::Joined;
    }));
    CHECK(!host->canStart()); // Bert and Carla have no slot yet
    CHECK(!host->setSlot(2, LobbySlotKind::Remote, peerOf[0])); // Anna is not in the game
    CHECK(host->setSlot(2, LobbySlotKind::Remote, peerOf[1]) && host->setSlot(3, LobbySlotKind::Remote, peerOf[2]));
    CHECK(host->canStart());
    // A peer plays one slot: Bert moves from 2 to 4.
    CHECK(host->setSlot(4, LobbySlotKind::Remote, peerOf[1]) && host->slots()[2].kind == LobbySlotKind::Open);
    CHECK(pump(*host, {b.get(), c.get()}, [&] {
        return b->lobby().slots[4].kind == LobbySlotKind::Remote && b->lobby().slots[4].peer == peerOf[1]
               && c->lobby().slots[3].name == "Carla" && b->peer() == peerOf[1];
    }));
    // The window's slot cycling: open -> the host's player -> computer -> Bert -> Carla -> open.
    screen.setFocus(6); // driver 6
    for (LobbySlotKind k : {LobbySlotKind::HostHuman, LobbySlotKind::Computer, LobbySlotKind::Remote}) {
        screen.input(LobbyScreen::Input::Right, host.get(), nullptr, now());
        CHECK(host->slots()[5].kind == k);
    }
    CHECK(host->slots()[4].kind == LobbySlotKind::Open); // Bert moved to 5 with the wheel
    screen.input(LobbyScreen::Input::Left, host.get(), nullptr, now());
    CHECK(host->slots()[5].kind == LobbySlotKind::Computer && !host->canStart()); // Bert has no slot now
    CHECK(host->setSlot(4, LobbySlotKind::Remote, peerOf[1]));
    CHECK(host->statuses() == (std::array<uint8_t, kPlayerSlots>{1, 2, 0, 1, 1, 2, 0, 0}));
    // Carla leaves: her slot opens, Bert sees it.
    c.reset();
    CHECK(pump(*host, {b.get()}, [&] { return b->lobby().slots[3].kind == LobbySlotKind::Open; }));
    CHECK(host->slots()[3].kind == LobbySlotKind::Open && !host->takeNotes().empty());
    // Escape with connections asks first; No keeps the lobby.
    screen.setFocus(0);
    CHECK(screen.input(LobbyScreen::Input::Back, host.get(), nullptr, now()).kind == LobbyScreen::Result::Kind::None);
    CHECK(screen.mode() == LobbyScreen::Mode::Confirm && screen.focus() == 2);
    CHECK(screen.input(LobbyScreen::Input::Accept, host.get(), nullptr, now()).kind == LobbyScreen::Result::Kind::None);
    CHECK(screen.mode() == LobbyScreen::Mode::Host);
    screen.input(LobbyScreen::Input::Back, host.get(), nullptr, now());
    screen.setFocus(1); // Ja
    CHECK(screen.input(LobbyScreen::Input::Accept, host.get(), nullptr, now()).kind == LobbyScreen::Result::Kind::Close);
    // The host's name: typed on the name row (SBINPUT's rules: no '.'), on driver 1 and at Bert.
    screen.setFocus(0);
    screen.type("Gast.geber", host.get(), nullptr);
    CHECK(screen.name() == "Gastgeber" && host->slots()[0].name == "Gastgeber");
    CHECK(pump(*host, {b.get()}, [&] { return b->lobby().slots[0].name == "Gastgeber"; }));
    // A joiner still waiting at the start hears that the game has begun.
    HelloMessage dora = mine;
    dora.name = "Dora";
    auto d = LobbyClient::join("127.0.0.1", host->port(), dora, board, towns, error);
    CHECK(pump(*host, {b.get(), d.get()}, [&] { return d->state() == LobbyClient::State::WaitingApproval
                                                       && host->peers().size() == 2; }));
    // Start: the host's window gives Start; Bert learns it.
    screen.setFocus(int(screen.rows(host.get(), nullptr).size()) - 2);
    CHECK(screen.input(LobbyScreen::Input::Accept, host.get(), nullptr, now()).kind == LobbyScreen::Result::Kind::Start);
    CHECK(host->start() && !host->start() && host->started());
    CHECK(pump(*host, {b.get()}, [&] { return b->state() == LobbyClient::State::Started; }));
    CHECK(!host->setSlot(6, LobbySlotKind::Computer)); // fixed once started
    CHECK(pump(*host, {d.get()}, [&] { return d->state() == LobbyClient::State::Refused; }));
    CHECK(d->reason() == "Das Spiel hat begonnen.");
    // The client's window: read-only slots, its own marked.
    {
        LobbyScreen client;
        client.setEnglish(true);
        client.openJoin("");
        client.showClient();
        const auto list = client.rows(nullptr, b.get());
        CHECK(list.size() == 9 && !list[0].enabled && list[4].value.find("<- you") != std::string::npos);
    }
    // The address row: typing, the pad's character wheel, parsing.
    {
        LobbyScreen s;
        s.openJoin("");
        s.setFocus(1); // the address row (the name row is first)
        s.type("192.168.0.7:x41998", nullptr, nullptr);
        CHECK(s.address() == "192.168.0.7:41998");
        LobbyScreen::Result r = s.input(LobbyScreen::Input::Accept, nullptr, nullptr, 0);
        CHECK(r.kind == LobbyScreen::Result::Kind::Connect && r.address == "192.168.0.7" && r.port == 41998);
        LobbyScreen pad;
        pad.openJoin("");
        pad.setFocus(1);
        pad.input(LobbyScreen::Input::Up, nullptr, nullptr, 0);   // "0" -> "1"
        pad.input(LobbyScreen::Input::Right, nullptr, nullptr, 0); // "10"
        pad.input(LobbyScreen::Input::Down, nullptr, nullptr, 0);  // "1f"
        CHECK(pad.address() == "1f");
        pad.input(LobbyScreen::Input::Erase, nullptr, nullptr, 0);
        CHECK(pad.address() == "1");
        std::string address;
        uint16_t port = 0;
        CHECK(LobbyScreen::parseAddress("::1", address, port) && address == "::1" && port == kDefaultPort);
        CHECK(LobbyScreen::parseAddress("[fe80::1]:5000", address, port) && address == "fe80::1" && port == 5000);
        CHECK(!LobbyScreen::parseAddress("1.2.3.4:70000", address, port));
        CHECK(!LobbyScreen::parseAddress("[::1", address, port) && !LobbyScreen::parseAddress("", address, port));
        CHECK(!LobbyScreen::parseAddress("127.0.0.1:", address, port) && !LobbyScreen::parseAddress("[::1]:", address, port));
        CHECK(!LobbyScreen::parseAddress("1.2.3.4:5:6", address, port) && !LobbyScreen::parseAddress("host", address, port));
        CHECK(LobbyScreen::parseAddress("::ffff:1.2.3.4", address, port) && port == kDefaultPort);
    }
    // A connection without its Hello is closed after the deadline (keepalives do not count).
    {
        auto quiet = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
        quiet->setHelloDeadline(200);
        auto silent = NetTransport::connect("127.0.0.1", quiet->port(), NetOptions{}, error);
        bool gone = false;
        for (int i = 0; i < 1000 && !gone; ++i) {
            quiet->update(now());
            std::vector<NetEvent> ev;
            silent->poll(ev);
            for (const NetEvent& e : ev) gone = gone || e.kind == NetEvent::Kind::Disconnected;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(gone && quiet->peers().empty());
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
