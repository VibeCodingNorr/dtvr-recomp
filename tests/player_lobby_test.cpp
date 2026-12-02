// SPDX-License-Identifier: GPL-3.0-only
// Tests of PLAYER as the host's lobby (src/player_lobby.hpp) and the new-game choice
// (src/new_game_choice.hpp), both recomp additions: seating from PLAYER's statuses, the
// driver cycle off -> human -> computer -> network player -> off with the joiner choice,
// the questions one after another in join order (a leaver's withdrawn), the host's and the
// joiner's messages, names, the strip's view, the joiner's view (client mode) and the
// address filter; the choice's items, ids and ways back.
#include "new_game_choice.hpp"
#include "lobby_screen.hpp"
#include "player_lobby.hpp"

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

void choiceTests() {
    namespace c = new_game_choice;
    const auto first = c::items(false, false);
    CHECK(first.size() == 3 && first[0].id == c::kSingle && first[0].text == "Einzelspieler"); // focused first
    CHECK(first[1].id == c::kMulti && first[1].text == "Mehrspieler");
    CHECK(first[2].id == c::kBackToTitle && first[2].text == "Zur\xFC" "ck" && (first[2].flags & 0x08)); // Escape's
    CHECK(!(first[0].flags & 0x08) && !(first[1].flags & 0x08) && c::items(false, true)[2].text == "Back");
    CHECK(c::choose(c::kBackToTitle) == c::Action::Title);
    const auto multi = c::items(true, false);
    CHECK(multi.size() == 3 && multi[0].text == "Spiel er\xF6" "ffnen" && multi[1].text == "Spiel beitreten");
    CHECK(multi[2].id == c::kBack && (multi[2].flags & 0x08) && !(multi[0].flags & 0x08)); // Escape's checked item
    const auto english = c::items(true, true);
    CHECK(english[0].text == "Host a game" && english[1].text == "Join a game" && english[2].text == "Back");
    CHECK(c::items(false, true)[0].text == "Single player" && c::items(false, true)[1].text == "Multiplayer");
    CHECK(c::choose(c::kSingle) == c::Action::Single && c::choose(c::kMulti) == c::Action::ShowMulti);
    CHECK(c::choose(c::kHost) == c::Action::Host && c::choose(c::kJoin) == c::Action::Join);
    CHECK(c::choose(c::kBack) == c::Action::ShowFirst);
    for (int id : {1020, 1021, 1022, 1023, 1024, 1025, 1026, 1060, 1066}) CHECK(c::choose(id) == c::Action::None);
    CHECK(c::escape(c::kFirstName) == c::Action::Title && c::escape(c::kMultiName) == c::Action::ShowFirst);
    CHECK(c::escape("MAIN") == c::Action::None && !c::isChoice("MAIN") && c::isChoice(c::kMultiName));
}

} // namespace

int main() {
    choiceTests();
    // Return in PLAYER: rally.exe starts from a name field too (seg1:2190 -> 0C3B); the
    // network lobby only with the star focused (recomp).
    CHECK(player_lobby::returnStarts(false, true, false, true) && player_lobby::returnStarts(false, false, false, true));
    CHECK(!player_lobby::returnStarts(false, false, true, false)); // nothing to start
    CHECK(!player_lobby::returnStarts(true, true, false, true) && !player_lobby::returnStarts(true, true, true, true));
    CHECK(!player_lobby::returnStarts(true, false, false, true) && player_lobby::returnStarts(true, false, true, true));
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

    // PLAYER's statuses become the host's slots.
    player_lobby::seat(*host, {0, 1, 2, 0, 0, 0, 0, 1});
    CHECK(host->slots()[0].kind == LobbySlotKind::Open && host->slots()[1].kind == LobbySlotKind::HostHuman);
    CHECK(host->slots()[2].kind == LobbySlotKind::Computer && host->slots()[7].kind == LobbySlotKind::HostHuman);
    CHECK(host->canStart());

    // Without a confirmed joiner the network state is skipped: off -> human -> computer -> off.
    CHECK(player_lobby::cycle(*host, 0) == LobbySlotKind::HostHuman);
    CHECK(player_lobby::cycle(*host, 0) == LobbySlotKind::Computer);
    CHECK(player_lobby::cycle(*host, 0) == LobbySlotKind::Open);
    CHECK(player_lobby::cycle(*host, 9) == LobbySlotKind::Open); // out of range: nothing

    PlayerHostView v = player_lobby::view(*host, false);
    CHECK(v.active && v.pictures[2] == 2 && v.pictures[1] == 1 && !v.network[1]);
    CHECK(v.status.find(std::to_string(host->port())) != std::string::npos);
    CHECK(v.info.find("Warte auf Mitspieler") != std::string::npos);

    // Two joiners wait; the first in join order is the one PLAYER shows.
    HelloMessage bert = mine, carla = mine;
    bert.name = "Bert";
    carla.name = "Carla";
    auto b = LobbyClient::join("127.0.0.1", host->port(), bert, board, towns, error);
    CHECK(pump(*host, {b.get()}, [&] { return player_lobby::waiting(*host) != nullptr; }));
    auto c = LobbyClient::join("127.0.0.1", host->port(), carla, board, towns, error);
    CHECK(pump(*host, {b.get(), c.get()}, [&] {
        int n = 0;
        for (const auto& p : host->peers()) n += p.state == LobbyHost::Peer::State::AwaitingApproval;
        return n == 2;
    }));
    const LobbyHost::Peer* first = player_lobby::waiting(*host);
    CHECK(first && first->name == "Bert");
    const int bertPeer = first ? first->peer : 0;
    // The questions (message window): one at a time, in join order.
    player_lobby::LobbyDialogs dialogs;
    auto q = dialogs.nextQuestion(*host, false);
    CHECK(q && q->question && q->peer == bertPeer && q->text == "Bert möchte beitreten. Annehmen?");
    CHECK(!dialogs.nextQuestion(*host, false) && dialogs.asked() == bertPeer && !dialogs.askedGone(*host));
    CHECK(host->approve(bertPeer, true, now())); // Ja
    CHECK(dialogs.askedGone(*host)); // answered: no longer waiting
    dialogs.answered();
    const LobbyHost::Peer* second = player_lobby::waiting(*host);
    CHECK(second && second->name == "Carla");
    const int carlaPeer = second ? second->peer : 0;
    q = dialogs.nextQuestion(*host, true);
    CHECK(q && q->peer == carlaPeer && q->text == "Carla wants to join. Accept?");
    CHECK(host->approve(carlaPeer, true, now()));
    dialogs.answered();
    CHECK(player_lobby::waiting(*host) == nullptr && !dialogs.nextQuestion(*host, false));
    CHECK(pump(*host, {b.get(), c.get()}, [&] {
        return b->state() == LobbyClient::State::Joined && c->state() == LobbyClient::State::Joined;
    }));
    CHECK(player_lobby::unseated(*host).size() == 2 && !host->canStart());
    v = player_lobby::view(*host, false);
    CHECK(v.info.find("Ohne Fahrer: Bert, Carla") == 0);

    // The fourth state takes the earliest unseated joiner; a network player's driver no
    // longer cycles (the game window asks whether he is to be removed).
    player_lobby::cycle(*host, 3); // human
    player_lobby::cycle(*host, 3); // computer
    CHECK(player_lobby::cycle(*host, 3) == LobbySlotKind::Remote && host->slots()[3].peer == bertPeer);
    CHECK(player_lobby::cycle(*host, 3) == LobbySlotKind::Remote && host->slots()[3].peer == bertPeer); // unchanged
    // Another driver: Bert is seated, so Carla is the only choice.
    player_lobby::cycle(*host, 4);
    player_lobby::cycle(*host, 4);
    CHECK(player_lobby::cycle(*host, 4) == LobbySlotKind::Remote && host->slots()[4].peer == carlaPeer);
    CHECK(host->canStart() && player_lobby::unseated(*host).empty());
    // The removal question names the network player, with Dr. Drago; one at a time.
    player_lobby::LobbyDialogs removal;
    const auto rq = removal.removeQuestion(*host, 3, false);
    CHECK(rq && rq->question && rq->drago && rq->peer == bertPeer && rq->text == "Soll Mitspieler Bert entfernt werden?");
    CHECK(!removal.removeQuestion(*host, 4, false) && removal.removing() == bertPeer && !removal.removeGone(*host));
    removal.removeAnswered(); // Nein: nothing changes
    CHECK(host->slots()[3].kind == LobbySlotKind::Remote && host->slots()[3].peer == bertPeer);
    CHECK(!removal.removeQuestion(*host, 1, true)); // a computer's driver: no question
    CHECK(removal.removeQuestion(*host, 4, true)->text == "Remove player Carla?");
    removal.removeAnswered();
    // A third driver finds no free joiner: computer -> off.
    player_lobby::cycle(*host, 5);
    player_lobby::cycle(*host, 5);
    CHECK(player_lobby::cycle(*host, 5) == LobbySlotKind::Open);

    v = player_lobby::view(*host, false);
    CHECK(v.network[3] && v.network[4] && v.pictures[3] == 1 && v.remote[3] == "Bert" && v.remote[4] == "Carla");
    CHECK(v.canStart && v.info.find("Warte auf Mitspieler") == 0);

    // Names: PLAYER's fields go to the lobby except the network players'; the game gets both.
    std::array<std::string, kPlayerSlots> fields = names;
    fields[1] = "Helmut";
    fields[3] = "Feld3";
    player_lobby::syncNames(*host, fields);
    CHECK(host->slots()[1].name == "Helmut" && host->slots()[3].name == "Bert");
    const auto game = player_lobby::gameNames(*host, fields);
    CHECK(game[1] == "Helmut" && game[3] == "Bert" && game[4] == "Carla" && game[0] == "Fahrer0");
    CHECK(pump(*host, {b.get(), c.get()}, [&] { return b->lobby().slots[1].name == "Helmut"; }));
    CHECK(host->statuses() == (std::array<uint8_t, kPlayerSlots>{0, 1, 2, 1, 1, 0, 0, 1}));

    // The joiner's PLAYER (client mode): Bert sees the host's drivers, his own marked.
    PlayerClientView cv = player_lobby::clientView(b.get(), false);
    CHECK(cv.active && cv.connected && cv.ownSlot == 3 && cv.names[3] == "Bert (du)");
    CHECK(cv.network[3] && cv.network[4] && cv.pictures[2] == 2 && cv.pictures[0] == 0 && cv.names[0].empty());
    CHECK(cv.names[1] == "Helmut" && cv.info.find("Beigetreten") == 0);
    CHECK(player_lobby::clientView(c.get(), true).names[4] == "Carla (you)");

    // Carla leaves: her driver is a computer again (as before her); the start waits for nothing of hers.
    host->takeEvents();
    c.reset();
    CHECK(pump(*host, {b.get()}, [&] { return host->slots()[4].kind == LobbySlotKind::Computer; }));
    CHECK(host->canStart());
    const auto left = player_lobby::LobbyDialogs::hostEvents(host->takeEvents()); // a message for the host
    CHECK(left.size() == 1 && !left[0].question && !left[0].drago && left[0].peer == carlaPeer
          && left[0].text.find("Carla hat die Verbindung getrennt") == 0);

    // A joiner who leaves while he is asked: his question is withdrawn, the next one follows.
    HelloMessage dora = mine, emil = mine;
    dora.name = "Dora";
    emil.name = "Emil";
    auto d = LobbyClient::join("127.0.0.1", host->port(), dora, board, towns, error);
    CHECK(pump(*host, {d.get()}, [&] { return player_lobby::waiting(*host) != nullptr; }));
    auto e = LobbyClient::join("127.0.0.1", host->port(), emil, board, towns, error);
    CHECK(pump(*host, {d.get(), e.get()}, [&] {
        int n = 0;
        for (const auto& p : host->peers()) n += p.state == LobbyHost::Peer::State::AwaitingApproval;
        return n == 2;
    }));
    q = dialogs.nextQuestion(*host, false);
    CHECK(q && q->text == "Dora möchte beitreten. Annehmen?");
    d.reset();
    CHECK(pump(*host, {e.get()}, [&] { return dialogs.askedGone(*host); }));
    CHECK(host->takeEvents().empty()); // not confirmed yet: no "left" message
    dialogs.answered();
    q = dialogs.nextQuestion(*host, false);
    CHECK(q && q->text == "Emil möchte beitreten. Annehmen?");
    CHECK(host->approve(q ? q->peer : 0, false, now())); // Nein
    CHECK(pump(*host, {e.get()}, [&] { return e->state() == LobbyClient::State::Refused; }));
    // The joiner's side: the refusal is told once per connection.
    player_lobby::LobbyDialogs joiner;
    const auto end = joiner.clientEnd(e.get(), 1, false);
    CHECK(end && !end->question && end->drago && end->text.find("Beitritt abgelehnt: Der Gastgeber hat abgelehnt") == 0);
    CHECK(!joiner.clientEnd(e.get(), 1, false) && !joiner.clientEnd(b.get(), 2, false)); // once; Bert is fine
    CHECK(!joiner.clientEnd(nullptr, 3, false));
    // A connection that never came about says so (not "ended").
    {
        auto probe = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
        const uint16_t closed = probe ? probe->port() : 1;
        probe.reset(); // nothing listens there now
        auto nobody = LobbyClient::join("127.0.0.1", closed, mine, board, towns, error);
        CHECK(nobody && pump(*host, {nobody.get()}, [&] { return nobody->state() == LobbyClient::State::Lost; }));
        CHECK(nobody && !nobody->everConnected());
        const auto failed = joiner.clientEnd(nobody.get(), 4, false);
        CHECK(failed && failed->text.find("Keine Verbindung zum Gastgeber möglich: ") == 0 && !failed->drago);
        CHECK(b->everConnected());
    }

    // Before a connection and after a refusal: nothing of the host's (the join dialog asks).
    cv = player_lobby::clientView(nullptr, false);
    CHECK(cv.active && !cv.connected && cv.info.empty());
    auto other = LobbyClient::join("127.0.0.1", host->port(), ProtocolCodec::hello(board, towns, Edition::EnglishRetail, "x"),
                                   board, towns, error);
    CHECK(pump(*host, {other.get()}, [&] { return other->state() == LobbyClient::State::Refused; }));
    cv = player_lobby::clientView(other.get(), false);
    CHECK(!cv.connected && cv.info.empty()); // the reason is a message
    const auto refused = host->takeEvents(); // the host's user is told of the refusal by the rules
    CHECK(refused.size() == 1 && refused[0].kind == LobbyEvent::Kind::Refused
          && refused[0].text.find("Ein Beitritt wurde abgelehnt: ") == 0);
    std::string address;
    CHECK(LobbyScreen::appendAddress(address, "127.0.0.1:41997") && address == "127.0.0.1:41997");
    CHECK(!LobbyScreen::appendAddress(address, "xyz ") && address == "127.0.0.1:41997");
    address.clear();
    LobbyScreen::appendAddress(address, "[FE80::1]");
    CHECK(address == "[fe80::1]");
    address.assign(63, '1');
    LobbyScreen::appendAddress(address, "234");
    CHECK(address.size() == 64);

    // A joiner's own choice of a driver (SeatRequest) and the host's removal (recomp).
    {
        auto h = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
        CHECK(h != nullptr);
        if (h) {
            player_lobby::seat(*h, {1, 2, 0, 0, 0, 0, 0, 0});
            HelloMessage hanna = mine, ida = mine;
            hanna.name = "Hanna";
            ida.name = "Ida";
            auto a = LobbyClient::join("127.0.0.1", h->port(), hanna, board, towns, error);
            CHECK(pump(*h, {a.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int ap = player_lobby::waiting(*h)->peer;
            CHECK(!h->requestSeat(ap, 2)); // not confirmed yet
            CHECK(h->approve(ap, true, now()) && player_lobby::seatAccepted(*h, ap) == 2);
            CHECK(pump(*h, {a.get()}, [&] { return a->state() == LobbyClient::State::Joined && a->lobby().slots[2].peer == ap; }));
            // The client's view: off and computer drivers can be asked for, the host's human not.
            PlayerClientView cv = player_lobby::clientView(a.get(), false);
            CHECK(cv.selectable[1] && cv.selectable[3] && !cv.selectable[0] && !cv.selectable[2]);
            // Over the network: Hanna asks for the computer's driver 1; her driver 2 is off again.
            CHECK(a->requestSeat(1));
            CHECK(pump(*h, {a.get()}, [&] { return h->slots()[1].kind == LobbySlotKind::Remote; }));
            CHECK(h->slots()[1].peer == ap && h->slots()[2].kind == LobbySlotKind::Open && h->origin(1) == LobbySlotKind::Computer);
            // On to the open driver 4: driver 1 is a computer again (it was one before her).
            CHECK(h->requestSeat(ap, 4) && h->slots()[1].kind == LobbySlotKind::Computer && h->slots()[1].name == "Fahrer1");
            CHECK(h->slots()[4].kind == LobbySlotKind::Remote && h->origin(4) == LobbySlotKind::Open);
            // Refused: the host's human, another network player's driver, a bad slot, an unknown peer.
            CHECK(!h->requestSeat(ap, 0) && !h->requestSeat(ap, 8) && !h->requestSeat(ap, -1) && !h->requestSeat(999, 3));
            auto b = LobbyClient::join("127.0.0.1", h->port(), ida, board, towns, error);
            CHECK(pump(*h, {a.get(), b.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int bp = player_lobby::waiting(*h)->peer;
            CHECK(h->approve(bp, true, now()) && player_lobby::seatAccepted(*h, bp) == 2);
            CHECK(!h->requestSeat(bp, 4) && h->slots()[4].peer == ap); // Hanna's driver
            // The host removes Ida (Ja): she hears why, her driver is off; Hanna stays.
            player_lobby::LobbyDialogs dialogs;
            CHECK(dialogs.removeQuestion(*h, 2, false) && dialogs.removing() == bp);
            CHECK(h->removePeer(bp, player_lobby::LobbyDialogs::removedReason(false), now()));
            dialogs.removeAnswered();
            CHECK(h->slots()[2].kind == LobbySlotKind::Open && h->slots()[4].peer == ap);
            CHECK(pump(*h, {a.get(), b.get()}, [&] { return b->state() == LobbyClient::State::Refused; }));
            CHECK(b->wasJoined() && b->reason() == "Der Gastgeber hat dich entfernt.");
            player_lobby::LobbyDialogs ends;
            const auto told = ends.clientEnd(b.get(), 1, false);
            CHECK(told && told->text == "Der Gastgeber hat dich entfernt." && told->drago);
            // A question open while the player leaves by himself is withdrawn (removeGone).
            CHECK(dialogs.removeQuestion(*h, 4, false) && !dialogs.removeGone(*h));
            a.reset();
            CHECK(pump(*h, {}, [&] { return dialogs.removeGone(*h); }));
            // After the start nobody moves or is removed.
            auto c = LobbyClient::join("127.0.0.1", h->port(), ida, board, towns, error);
            CHECK(pump(*h, {c.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int cp = player_lobby::waiting(*h)->peer;
            CHECK(h->approve(cp, true, now()) && player_lobby::seatAccepted(*h, cp) >= 0);
            CHECK(h->start() && !h->requestSeat(cp, 6) && !h->removePeer(cp, "x", now()));
        }
    }

    // A reopened network game (recomp, save format 10): the saved network players' slots wait.
    {
        auto h = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
        CHECK(h != nullptr);
        if (h) {
            std::array<std::string, kPlayerSlots> seats;
            seats[1] = "Bert";
            seats[3] = "Carla";
            seats[5] = "Gone"; // a free slot in the save: no seat
            h->resume({1, 1, 2, 1, 0, 0, 0, 0}, seats);
            CHECK(h->resumed() && h->slots()[1].kind == LobbySlotKind::Waiting && h->slots()[1].name == "Bert");
            CHECK(h->slots()[3].kind == LobbySlotKind::Waiting && h->slots()[0].kind == LobbySlotKind::HostHuman);
            CHECK(h->slots()[2].kind == LobbySlotKind::Computer && h->slots()[5].kind == LobbySlotKind::Open);
            CHECK(h->savedSeat(5).empty() && !h->canStart()); // waiting slots block the start
            CHECK(h->discoveryAnswer().resumed && h->discoveryAnswer().freeDrivers == 2);
            PlayerHostView hv = player_lobby::view(*h, false);
            CHECK(hv.network[1] && hv.remote[1] == "wartet auf Bert" && hv.info.find("Wartet auf Bert, Carla") == 0);
            // Fixed slots do not cycle.
            CHECK(player_lobby::cycle(*h, 0) == LobbySlotKind::HostHuman && player_lobby::cycle(*h, 2) == LobbySlotKind::Computer);
            CHECK(player_lobby::cycle(*h, 5) == LobbySlotKind::Open);
            // "bert" (lower case, as seg10:22CA compares) is placed on Bert's slot on Ja.
            HelloMessage bertLower = mine, dora = mine;
            bertLower.name = "bert";
            dora.name = "Dora";
            auto b = LobbyClient::join("127.0.0.1", h->port(), bertLower, board, towns, error);
            CHECK(pump(*h, {b.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int bp = player_lobby::waiting(*h)->peer;
            CHECK(h->approve(bp, true, now()) && player_lobby::seatAccepted(*h, bp) == 1);
            CHECK(pump(*h, {b.get()}, [&] { return b->state() == LobbyClient::State::Joined && b->lobby().resumed; }));
            PlayerClientView cv = player_lobby::clientView(b.get(), false);
            CHECK(cv.names[3] == "wartet: Carla" && cv.network[3] && !cv.selectable[3] && !cv.selectable[5]);
            // Dora matches nobody: she waits; the host may put her on Carla's slot.
            auto d = LobbyClient::join("127.0.0.1", h->port(), dora, board, towns, error);
            CHECK(pump(*h, {b.get(), d.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int dp = player_lobby::waiting(*h)->peer;
            CHECK(h->approve(dp, true, now()) && player_lobby::seatAccepted(*h, dp) == -1);
            CHECK(!h->requestSeat(dp, 3)); // not her saved slot
            CHECK(player_lobby::cycle(*h, 3) == LobbySlotKind::Remote && h->slots()[3].peer == dp);
            // Removed: Carla's slot waits again (not off).
            CHECK(h->removePeer(dp, "x", now()) && h->slots()[3].kind == LobbySlotKind::Waiting && h->slots()[3].name == "Carla");
            // The host plays it himself or gives it to a computer, or lets it wait again.
            CHECK(player_lobby::cycle(*h, 3) == LobbySlotKind::HostHuman);
            CHECK(player_lobby::cycle(*h, 3) == LobbySlotKind::Computer);
            CHECK(player_lobby::cycle(*h, 3) == LobbySlotKind::Waiting);
            player_lobby::cycle(*h, 3);
            player_lobby::cycle(*h, 3); // computer
            CHECK(h->canStart()); // every saved player placed or given away
            // Bert leaves: his slot waits again and the start waits for him.
            b.reset();
            CHECK(pump(*h, {}, [&] { return h->slots()[1].kind == LobbySlotKind::Waiting; }));
            CHECK(!h->canStart() && h->slots()[1].name == "Bert");
            CHECK(LobbyHost::namesMatch("Armin", "aRMIN") && !LobbyHost::namesMatch("Armin", "Armin ")
                  && !LobbyHost::namesMatch("", ""));
        }
    }

    // Accepted (Ja): the first driver that is off becomes the joiner's; without one he waits.
    {
        auto h = LobbyHost::open(0, mine, board, towns, names, error, "127.0.0.1");
        CHECK(h != nullptr);
        if (h) {
            player_lobby::seat(*h, {1, 2, 2, 0, 0, 2, 2, 2});
            HelloMessage fritz = mine, gina = mine;
            fritz.name = "Fritz";
            gina.name = "Gina";
            auto f = LobbyClient::join("127.0.0.1", h->port(), fritz, board, towns, error);
            CHECK(pump(*h, {f.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int fp = player_lobby::waiting(*h) ? player_lobby::waiting(*h)->peer : 0;
            CHECK(player_lobby::seatAccepted(*h, fp) == -1); // not accepted yet
            CHECK(h->approve(fp, true, now()) && player_lobby::seatAccepted(*h, fp) == 3);
            CHECK(h->slots()[3].kind == LobbySlotKind::Remote && h->slots()[3].peer == fp && h->slots()[3].name == "Fritz");
            CHECK(player_lobby::seatAccepted(*h, fp) == -1 && h->slots()[4].kind == LobbySlotKind::Open); // once
            CHECK(player_lobby::view(*h, false).network[3] && player_lobby::view(*h, false).remote[3] == "Fritz");
            h->setSlot(4, LobbySlotKind::Computer); // no driver off any more
            auto g = LobbyClient::join("127.0.0.1", h->port(), gina, board, towns, error);
            CHECK(pump(*h, {f.get(), g.get()}, [&] { return player_lobby::waiting(*h) != nullptr; }));
            const int gp = player_lobby::waiting(*h) ? player_lobby::waiting(*h)->peer : 0;
            CHECK(h->approve(gp, true, now()) && player_lobby::seatAccepted(*h, gp) == -1);
            CHECK(player_lobby::unseated(*h).size() == 1 && !h->canStart()); // Gina waits for a driver button
            CHECK(player_lobby::seatAccepted(*h, 999) == -1);
        }
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
