// SPDX-License-Identifier: GPL-3.0-only
// A complete network game over loopback in one process (stage B4a): the host's game with
// its own human, two network players and a computer; the host's clock waits for the
// network players' views (Pending / PresentationDone), the clients play by their
// PublicState and send commands. At the end every client's state equals the host's state
// for its slot. A second game loses a client: the game pauses until the host hands the
// slot over, then finishes.
#include "net_session.hpp"
#include "snapshot.hpp"

#include <chrono>
#include <functional>
#include <cstdio>
#include <memory>
#include <random>
#include <thread>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

constexpr uint32_t kSession = 1;

Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    static constexpr uint16_t odd[6] = {3, 1, 5, 2, 3, 5};
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? odd[size_t(i / 2)] : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 15000 * e + 1000 * i);
            t.entries[size_t(e)].words = {uint16_t(4 + e), uint16_t(1 + e), 0};
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

struct Choice { CommandKind kind; int a; int b; };

// A player's next command from what he sees (the host's human and the clients alike).
Choice choose(const TableState& s, const Game::ObstacleQuestion& question, EventKind offer, int me, std::minstd_rand& r) {
    using K = CommandKind;
    if (s.phase() == GamePhase::Statement) return {K::CloseStatement, 0, -1};
    if (s.phase() == GamePhase::Risiko) return {r() % 2 ? K::RisikoPress : K::RisikoStop, 0, -1};
    if (question.card >= 0) return {K::AnswerObstacle, int(r() % 2), -1};
    if (offer != EventKind::None) return {K::DeclineInvestment, 0, -1};
    if (s.yellowCardPending()) return {K::DiscardForCard, int(r() % 8), -1};
    switch (s.phase()) {
    case GamePhase::Roll: return {K::Roll, 0, -1};
    case GamePhase::Move: // drive on (mostly right), Return once the steps are used
        if (s.moveComplete() && r() % 2) return {K::PressReturn, 1, -1};
        return {K::Step, int(r() % 4 ? Direction::Right : Direction::Left), -1};
    case GamePhase::Arrived:
        if (s.cash(me) < 0) // a forced sale: one of his own entries not rented out (seg1:57A4)
            for (size_t t = 0; t < s.economy().townCount(); ++t)
                for (int e = 0; e < 10; ++e) {
                    const PropertyState& p = s.economy().town(int(t)).entries[size_t(e)];
                    if (p.owner == uint8_t(me) && p.landlord == kNoOwner && r() % 2) return {K::ForcedSell, int(t), e};
                }
        if (r() % 12 == 0) return {K::BuyProperty, int(r() % 4), -1};
        return {K::EndTurn, 0, -1};
    default: return {K::EndTurn, 0, -1};
    }
}

// The host's window as the clock: the steps it would propose where they are due.
void hostClock(HostClock& clock, const Game& g) {
    if (g.phase() == Game::Phase::Balance) {
        for (ClockKind k : {ClockKind::BalanceAnnounce, ClockKind::BalanceSpeak, ClockKind::BalanceClose, ClockKind::BalanceFinish})
            if (clock.propose(k).event.result) break;
        return;
    }
    if (g.phase() == Game::Phase::Statement && g.isComputer(g.statementPlayer())) {
        clock.propose(ClockStep{ClockKind::ComputerCall, CommandKind::CloseStatement, 0, -1});
        return;
    }
    if (g.spinPending()) clock.propose(ClockKind::FinishSpin);
    if (g.lastFieldPending()) clock.propose(ClockKind::SettleLastField);
    if (g.phase() == Game::Phase::Risiko && g.isComputer(g.currentPlayer())) clock.propose(ClockKind::RisikoTick);
    if (g.phase() == Game::Phase::Risiko && !(clock.now() % 7)) clock.propose(ClockKind::RisikoTick);
    if (g.computerControls() || g.computerTurnRunning())
        if (!clock.propose(ClockKind::ComputerAdvance).event.result && !g.computerTurnRunning())
            clock.propose(ClockKind::RunComputerTurn);
}

std::vector<uint8_t> stateBytes(const PublicState& s) {
    PublicSnapshotMessage m;
    m.state.emplace(s);
    return ProtocolCodec::encode(m);
}

struct Player { // a network player: his transport, session and his last unanswered command
    std::unique_ptr<NetTransport> net;
    std::unique_ptr<NetClientSession> session;
    int slot = -1;
    uint64_t waiting = 0;
    std::minstd_rand r;
    std::unique_ptr<Game> mirror; // what his window shows (stage B4b)
    int notices = 0, sounds = 0;
};

// No game may spin: a loop that ends neither by its game's end nor by a change of the
// authority's revision for kStallIterations, or that runs more than kMaxIterations or longer
// than kGameDeadline, fails at once. Round mp-net-parity7: the host played a lost player's
// slot with slot 0's choices, so in that slot's forced sale it sold nothing and its EndTurn
// (accepted, false, a new revision each time: a state and a mirror sent every iteration) ran
// all 400000 iterations, minutes under a parallel ctest (a game takes about 3 s).
constexpr int kStallIterations = 50000;
constexpr int kMaxIterations = 400000;
constexpr auto kGameDeadline = std::chrono::seconds(60);

// Plays a game; `dropAt`: the authority's revision at which the second client leaves (-1
// never; a revision, not an iteration: how many iterations a game takes depends on the load).
void playGame(uint16_t seed, int dropAt, int stages) {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 1, 2, 0, 0, 0, 0}, stages, seed);
    g.setSpinPresentation(true);
    g.setArrivalConfirm(true);
    g.setStatementWindow(true);
    g.setBalanceWindow(true);
    // No random events: their road obstacles can shut a vehicle in on the ring (the bots
    // drive blindly); every rule of the session stays.
    g.setRandomEvents(false);
    Authority au(g, kSession);
    HostClock clock(au, AckPolicy::Network);
    // The host's view (its window in a real game): the reels not drawn, the vehicle aligned.
    au.setHostView([] { return false; }, [] { return true; });
    NetOptions options;
    std::string error;
    auto hostNet = NetTransport::host("127.0.0.1", 0, options, error);
    std::vector<Player> players(2);
    std::vector<std::pair<int, int>> seats;
    std::vector<NetEvent> events;
    for (int k = 0; k < 2; ++k) { // one after the other, so that the host's peer k + 1 is client k
        players[size_t(k)].net = NetTransport::connect("127.0.0.1", hostNet->port(), options, error);
        players[size_t(k)].slot = k + 1;
        players[size_t(k)].r.seed(seed * 17u + unsigned(k));
        for (int i = 0; i < 2000 && int(seats.size()) == k; ++i) {
            hostNet->poll(events);
            for (const NetEvent& e : events)
                if (e.kind == NetEvent::Kind::Connected) seats.emplace_back(e.peer, k + 1);
            events.clear();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    CHECK(seats.size() == 2);
    for (auto& p : players) { // the clients' Connected events, so that they may send
        for (int i = 0; i < 2000; ++i) {
            std::vector<NetEvent> ce;
            p.net->poll(ce);
            if (!ce.empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    for (const auto& [peer, slot] : seats) CHECK(au.assignRemote(slot, peer));
    for (size_t k = 0; k < 2; ++k) {
        players[k].session = std::make_unique<NetClientSession>(*players[k].net, seats[k].first, seats[k].second, board, towns);
        players[k].mirror = std::make_unique<Game>(board, towns, std::array<uint8_t, kPlayerSlots>{1, 1, 0, 0, 0, 0, 0, 0}, 1, 1);
        players[k].session->setMirror(players[k].mirror.get());
    }
    NetHostSession host(*hostNet, au, clock, g, board, towns, seats);
    host.setPublishInterval(seed == 4 ? 5 : 0); // seed 4 bundles its updates (5 ms; 50 in the game)
    std::vector<uint64_t> forged; // commands of client 1 for other slots and clients
    std::minstd_rand hostR(seed);
    bool paused = false, handed = false;
    int iterations = 0, stalled = 0;
    uint64_t lastRevision = au.revision();
    bool dropped = false;
    const auto started = std::chrono::steady_clock::now();
    for (; g.phase() != Game::Phase::GameOver; ++iterations) {
        if (au.revision() != lastRevision) {
            lastRevision = au.revision();
            stalled = 0;
        }
        if (++stalled > kStallIterations || iterations >= kMaxIterations
            || std::chrono::steady_clock::now() - started > kGameDeadline) {
            std::fprintf(stderr, "seed %u: stalled at revision %llu (phase %d, acting %d, forced sale %d)\n",
                         unsigned(seed), (unsigned long long)au.revision(), int(g.phase()), Authority::actingSlot(g),
                         int(g.forcedSale()));
            break;
        }
        if (!dropped && dropAt >= 0 && au.revision() >= uint64_t(dropAt)) {
            dropped = true;
            players[1].session.reset();
            players[1].net.reset(); // the second client leaves
        }
        if (host.paused()) {
            paused = true;
            const int slot = *host.lostSlots().begin();
            if (!host.giveToComputer(slot)) handed = host.giveToHost(slot) || handed; // inside his move: the host plays
            else handed = true;
        }
        if (!host.paused()) hostClock(clock, g);
        clock.advance(1);
        // The host's own human (slot 0, and a lost player's slot it plays on), commands as
        // client 0. Its choice is the acting slot's: a forced sale sells that slot's entries
        // (with slot 0's the host's EndTurn was refused for good, round mp-net-parity7).
        if (!host.paused() && !g.isComputer(Authority::actingSlot(g)) && au.control(Authority::actingSlot(g)).client == kHostClient) {
            const Choice c = choose(g, g.obstacleQuestion(), g.investmentOffer(), Authority::actingSlot(g), hostR);
            Command cmd;
            cmd.session = kSession;
            cmd.id = uint64_t(iterations) + 1;
            cmd.expectedRevision = au.revision();
            cmd.client = kHostClient;
            cmd.slot = Authority::actingSlot(g);
            cmd.kind = c.kind;
            cmd.a = c.a;
            cmd.b = c.b;
            au.submit(cmd);
        }
        g.takeNotices();
        g.takeSounds();
        g.takeFilms();
        g.takeMusic();
        if (iterations % 3 == 0) host.beginFrame(uint32_t(iterations), 0, 0); // protocol 31: the digests
        host.update();
        for (Player& p : players) {
            if (!p.session) continue;
            p.session->update();
            for (const PendingMessage& pm : p.session->takePending()) p.session->presentationDone(pm.pending);
            // The mirror carries no computer plan (they tell what the computers do next).
            CHECK(p.mirror->computerCard().slot < 0 && !p.mirror->computerTown().pending
                  && !p.mirror->computerShop().pending && !p.mirror->computerSale().pending);
            if (&p == &players[0] && iterations % 37 == 0) { // forged: another slot, another client
                const int other = int(p.r() % kPlayerSlots);
                if (other != p.slot)
                    forged.push_back(p.session->submitClaiming(other, int(p.r() % 3), CommandKind(p.r() % kCommandKinds),
                                                               int(p.r() % 8), int(p.r() % 8)));
            }
            p.notices += int(p.mirror->takeNotices().size()); // the window's part
            p.sounds += int(p.mirror->takeSounds().size());
            p.mirror->takeFilms();
            p.mirror->takeMusic();
            const PublicState* s = p.session->state();
            if (!s || (p.waiting && !p.session->result(p.waiting))) continue;
            if (s->currentPlayer() != p.slot && s->phase() != GamePhase::Statement) continue;
            const Choice c = choose(*s, s->obstacleQuestion(), s->investmentOffer(), p.slot, p.r);
            p.waiting = p.session->submit(c.kind, c.a, c.b);
        }
        if (iterations % 64 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    std::printf("seed %u: %d iterations, phase %d, revision %llu, paused %d\n", unsigned(seed), iterations,
                int(g.phase()), (unsigned long long)au.revision(), int(paused));
    CHECK(g.phase() == Game::Phase::GameOver);
    if (dropAt >= 0) CHECK(paused && handed);
    CHECK(host.resyncsSent() == 0);
    // Every client has the host's state for its slot.
    for (int k = 0; k < 200; ++k) {
        host.update();
        for (Player& p : players)
            if (p.session) p.session->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    for (Player& p : players) {
        if (!p.session) continue;
        CHECK(p.session->state() && p.session->revision() == au.revision());
        if (p.session->state()) CHECK(stateBytes(*p.session->state()) == stateBytes(PublicState(g, p.slot)));
        // The mirror shows what the slot may see and nothing more.
        CHECK(p.session->mirrorRevision() == au.revision());
        CHECK(stateBytes(PublicState(*p.mirror, p.slot)) == stateBytes(PublicState(g, p.slot)));
        // Every hand as the host has it (user decision 2026-12-02: hands are public).
        for (int q = 0; q < kPlayerSlots; ++q) {
            CHECK(p.mirror->hand(q) == g.hand(q));
            for (uint8_t c : g.hand(q))
                if (c != Deck::kTaken) CHECK(p.mirror->cardTypeOfSlot(c) == g.cardTypeOfSlot(c));
        }
        CHECK(p.mirror->deck().remaining() == int(g.shopOffers().size()));
        CHECK(p.mirror->sessionRandom().state() != g.sessionRandom().state() || g.sessionRandom().state() == 1);
        CHECK(p.notices > 0 && p.sounds > 0);
        // Protocol 31: the host's digests were compared with the mirror throughout the game
        // and never differed (the mirror's snapshot again equals the text the host sent).
        CHECK(p.session->mirrorCheck().checked() > 20);
        CHECK(p.session->mirrorCheck().mismatches() == 0 && p.session->mirrorCheck().resyncs() == 0);
        if (&p == &players[0]) {
            int answered = 0;
            for (uint64_t id : forged)
                if (const auto r = p.session->result(id)) {
                    ++answered;
                    CHECK(!r->accepted); // never applied
                }
            CHECK(!forged.empty() && answered > 0);
        }
    }
}


// The client's window reaches a clock step before the host's Pending for it (or after):
// either way the host makes the step at once (before round mp-net-turn2: not after its timeout).
void pendingOrder(bool windowFirst) {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, std::array<uint8_t, kPlayerSlots>{1, 2, 0, 0, 0, 0, 0, 0}, 1, 11);
    g.setSpinPresentation(true);
    g.setRandomEvents(false);
    Authority au(g, kSession);
    HostClock clock(au, AckPolicy::Network); // no timeout (round mp-net-turn2)
    std::string error;
    auto hostNet = NetTransport::host("127.0.0.1", 0, NetOptions{}, error);
    auto clientNet = NetTransport::connect("127.0.0.1", hostNet->port(), NetOptions{}, error);
    int peer = -1;
    for (int i = 0; i < 2000 && peer < 0; ++i) {
        std::vector<NetEvent> ev;
        hostNet->poll(ev);
        for (const NetEvent& e : ev)
            if (e.kind == NetEvent::Kind::Connected) peer = e.peer;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (int i = 0; i < 2000; ++i) { // the client's Connected
        std::vector<NetEvent> ev;
        clientNet->poll(ev);
        if (!ev.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const int me = g.currentPlayer();
    CHECK(me == 0 && au.assignRemote(me, peer));
    NetHostSession host(*hostNet, au, clock, g, board, towns, {{peer, me}});
    host.setPublishInterval(0);
    NetClientSession client(*clientNet, peer, me, board, towns);
    CHECK(!client.awaitingHost());
    const uint64_t roll = client.submit(CommandKind::Roll);
    CHECK(client.awaitingHost()); // recomp: no answer yet: the window must not reopen ONFIELD
    auto pump = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 3000; ++i) {
            host.update();
            client.update();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return done();
    };
    CHECK(pump([&] { return client.result(roll) && client.revision() == au.revision() && g.spinPending(); }));
    CHECK(pump([&] { return !client.awaitingHost(); })); // answered and its state mirrored
    CHECK(client.mirrorRevision() >= client.result(roll)->revision);
    const auto start = std::chrono::steady_clock::now();
    if (windowFirst) client.proposed(ClockKind::FinishSpin); // the slot window closed first
    CHECK(!clock.propose(ClockKind::FinishSpin).made && g.spinPending()); // the host waits for the client
    CHECK(pump([&] {
        if (!windowFirst) // the Pending came first: the window answers when it gets there
            for (const PendingMessage& m : client.takePending()) client.presentationDone(m.pending);
        clock.advance(0);
        return !g.spinPending();
    }));
    const auto took = std::chrono::steady_clock::now() - start;
    CHECK(took < std::chrono::seconds(2)); // no timeout
    // The host window's presentations reach the client (recomp: a skip at the host ends
    // the client's presentation).
    CHECK(client.show() == nullptr || client.show()->announceSerial == 0);
    ShowState show;
    show.announceSerial = 1;
    show.announceActive = true;
    host.setShow(show);
    CHECK(pump([&] { return client.show() && *client.show() == show; }));
    show.announceActive = false; // skipped at the host
    host.setShow(show);
    CHECK(pump([&] { return client.show() && !client.show()->announceActive; }));
    CHECK(ShowState::passed(client.show()->announceSerial, client.show()->announceActive, 1));
    // The input owner's window input (protocol 11): the client's own reaches the host's hook
    // in order and InputDone with the host's revision; another slot's is refused; the host's
    // own reaches the client's hook, never the client's own slot's echo.
    std::vector<InputMessage> atHost, atClient;
    std::vector<uint64_t> doneAtHost, doneAtClient, ownDone;
    host.setInputHooks([&](const InputMessage& m) { atHost.push_back(m); },
                       [&](int, uint64_t r) { doneAtHost.push_back(r); });
    bool holdNext = false; // the window waits for its presentation point (protocol 11)
    // Protocol 27: the host sends the owner's InputDone back to him as well.
    client.setInputHooks([&](const InputMessage& m) { atClient.push_back(m); return !holdNext; },
                         [&](int slot, uint64_t r) { (slot == me ? ownDone : doneAtClient).push_back(r); });
    int owner = 1; // the host's window takes the computer's input now (its turn)
    host.setInputOwner([&] { return owner; });
    InputMessage key;
    key.slot = me;
    key.key = 13;
    client.sendInput(key); // his own slot, but not the owner: dropped (a client rolling for the host)
    client.sendInputDone();
    CHECK(pump([&] { return !doneAtHost.empty(); }));
    CHECK(atHost.empty());
    doneAtHost.clear();
    owner = me;
    key.revision = ~0ull >> 1; // a point far ahead of the host: never beyond its revision
    client.sendInput(key);
    key.revision = au.revision();
    InputMessage forged = key;
    forged.slot = 1; // the computer's slot: not his
    client.sendInput(forged);
    client.sendInputDone();
    CHECK(pump([&] { return !doneAtHost.empty(); }));
    CHECK(atHost.size() == 1 && atHost[0] == key && doneAtHost[0] == au.revision());
    CHECK(pump([&] { return ownDone.size() == 2; })); // his own InputDone back, with the same revision
    CHECK(ownDone[1] == au.revision());
    // Round mp-net-parity8: his next input waits at the host until the InputDone of his last
    // press (after its commands); a motion is taken without one, but in order.
    atHost.clear();
    InputMessage second = key;
    second.key = 40;
    InputMessage motion = key;
    motion.kind = InputKind::Motion;
    motion.x = 7;
    client.sendInput(key);
    client.sendInput(second);
    client.sendInput(motion);
    CHECK(pump([&] { return atHost.size() == 1 && host.heldInputs(peer) == 2; }));
    for (int i = 0; i < 20; ++i) { host.update(); client.update(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    CHECK(atHost.size() == 1 && atHost[0] == key);
    client.sendInputDone(); // the first press is done: the second is taken, the motion waits for it
    CHECK(pump([&] { return atHost.size() == 2 && host.heldInputs(peer) == 1; }));
    CHECK(atHost[1] == second);
    client.sendInputDone();
    CHECK(pump([&] { return atHost.size() == 3 && host.heldInputs(peer) == 0; }));
    CHECK(atHost[2] == motion);
    client.sendInputDone(); // the motion's
    // Protocol 26: the posted close of his forced sale is a press: his next input waits for
    // its InputDone (after the EndTurn it produced).
    atHost.clear();
    InputMessage posted = key;
    posted.kind = InputKind::PostedClose;
    posted.key = 0;
    client.sendInput(posted);
    client.sendInput(second);
    CHECK(pump([&] { return atHost.size() == 1 && host.heldInputs(peer) == 1; }));
    CHECK(atHost[0] == posted);
    client.sendInputDone();
    CHECK(pump([&] { return atHost.size() == 2 && host.heldInputs(peer) == 0; }));
    client.sendInputDone();
    // Protocol 28: a client's save dialog labels are refused (only the host saves), his claim
    // to be the host is cleared, and his options opened again are a press like PostedClose.
    atHost.clear();
    InputMessage labels = key;
    labels.kind = InputKind::SaveLabels;
    labels.key = 0;
    labels.texts.assign(kSaveLabels, "leer");
    InputMessage claimed = key;
    claimed.fromHost = true;
    InputMessage options = key;
    options.kind = InputKind::Options;
    options.key = 0;
    client.sendInput(labels);
    client.sendInput(claimed);
    client.sendInput(options);
    client.sendInput(second);
    CHECK(pump([&] { return atHost.size() == 1 && host.heldInputs(peer) == 2; }));
    claimed.fromHost = false;
    CHECK(atHost[0] == claimed);
    client.sendInputDone();
    CHECK(pump([&] { return atHost.size() == 2 && host.heldInputs(peer) == 1; }));
    CHECK(atHost[1] == options);
    client.sendInputDone();
    CHECK(pump([&] { return atHost.size() == 3 && host.heldInputs(peer) == 0; }));
    client.sendInputDone();
    // Protocol 30: his key on a show (ShowSkip) is a press like his other keys.
    atHost.clear();
    InputMessage skip = key;
    skip.kind = InputKind::ShowSkip;
    skip.x = int32_t(SkipShow::Finish);
    skip.y = 1;
    client.sendInput(skip);
    client.sendInput(second);
    CHECK(pump([&] { return atHost.size() == 1 && host.heldInputs(peer) == 1; }));
    CHECK(atHost[0] == skip);
    client.sendInputDone();
    CHECK(pump([&] { return atHost.size() == 2 && host.heldInputs(peer) == 0; }));
    client.sendInputDone();
    atHost.clear();
    owner = 1; // not his any more: dropped, and nothing waits for it
    client.sendInput(key);
    client.sendInput(second);
    client.sendInputDone();
    CHECK(pump([&] { return doneAtHost.size() >= 9 && host.heldInputs(peer) == 0; }));
    CHECK(atHost.empty());
    owner = me;
    doneAtHost.clear();
    atHost.clear();
    InputMessage hostKey;
    hostKey.slot = 1;
    hostKey.kind = InputKind::ButtonDown;
    hostKey.button = 1;
    hostKey.x = 5;
    host.shareInput(hostKey);
    host.shareInputDone(1);
    CHECK(pump([&] { return !doneAtClient.empty(); }));
    CHECK(atClient.size() == 1 && atClient[0] == hostKey && doneAtClient[0] == au.revision());
    // A held input: the host's later messages wait in order until the window releases it.
    holdNext = true;
    host.shareInput(hostKey);
    host.shareInputDone(1);
    CHECK(pump([&] { return atClient.size() == 2; }));
    for (int i = 0; i < 50; ++i) { host.update(); client.update(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    CHECK(client.held() && doneAtClient.size() == 1);
    holdNext = false;
    client.release();
    CHECK(!client.held() && doneAtClient.size() == 2);
    // A computer's window steps (protocol 14): they reach the client's hook in the host's
    // order, after the state the step left; a held one holds the host's later messages.
    std::vector<ComputerStepMessage> steps;
    std::vector<uint64_t> stepRevisions;
    bool holdStep = false;
    client.setComputerStepHook([&](const ComputerStepMessage& m) {
        steps.push_back(m);
        stepRevisions.push_back(client.mirrorRevision());
        return !holdStep;
    });
    ComputerStepMessage open;
    open.window = ComputerWindow::Town;
    open.op = kComputerStepOpen;
    open.value = 3;
    ComputerStepMessage row = open;
    row.op = 8; // TownReplayOp::RowReturn
    row.value = 2;
    row.aux = 5;
    row.flags = kStepActed | kStepResult;
    host.shareComputerStep(open);
    host.shareComputerStep(row);
    CHECK(pump([&] { return steps.size() == 2; }));
    CHECK(steps[0] == open && steps[1] == row);
    CHECK(stepRevisions[0] == au.revision() && stepRevisions[1] == au.revision());
    holdStep = true;
    host.shareComputerStep(open);
    host.shareInputDone(1);
    CHECK(pump([&] { return steps.size() == 3; }));
    for (int i = 0; i < 50; ++i) { host.update(); client.update(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    CHECK(client.held() && doneAtClient.size() == 2);
    holdStep = false;
    client.release();
    CHECK(!client.held() && doneAtClient.size() == 3);
}

} // namespace

int main() {
    pendingOrder(true);
    pendingOrder(false);
    // Complete games of one stage (start, destination, the Master-Rallye's end).
    playGame(3, -1, 1);
    playGame(8, -1, 1);
    playGame(4, -1, 1);
    playGame(5, 40, 1); // the second client leaves during the game (at revision 40)

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
