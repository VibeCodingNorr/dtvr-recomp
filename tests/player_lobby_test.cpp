// SPDX-License-Identifier: GPL-3.0-only
// Tests of PLAYER as the host's lobby (src/player_lobby.hpp) and the new-game choice
// (src/new_game_choice.hpp), both recomp additions: seating from PLAYER's statuses, the
// driver cycle off -> human -> computer -> network player -> off with the joiner choice,
// the waiting joiner, names, the strip's view, the joiner's view (client mode) and the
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
    CHECK(first.size() == 2 && first[0].id == c::kSingle && first[0].text == "Einzelspieler"); // focused first
    CHECK(first[1].id == c::kMulti && first[1].text == "Mehrspieler");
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

    PlayerHostView v = player_lobby::view(*host, false, "");
    CHECK(v.active && v.waitingPeer == 0 && v.pictures[2] == 2 && v.pictures[1] == 1 && !v.network[1]);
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
    v = player_lobby::view(*host, false, "");
    CHECK(v.waitingPeer == bertPeer && v.waiting == "Bert möchte beitreten:" && v.accept == "Annehmen");
    CHECK(player_lobby::view(*host, true, "").refuse == "Refuse");
    CHECK(host->approve(bertPeer, true, now()));
    const LobbyHost::Peer* second = player_lobby::waiting(*host);
    CHECK(second && second->name == "Carla");
    const int carlaPeer = second ? second->peer : 0;
    CHECK(host->approve(carlaPeer, true, now()));
    CHECK(player_lobby::waiting(*host) == nullptr);
    CHECK(pump(*host, {b.get(), c.get()}, [&] {
        return b->state() == LobbyClient::State::Joined && c->state() == LobbyClient::State::Joined;
    }));
    CHECK(player_lobby::unseated(*host).size() == 2 && !host->canStart());
    v = player_lobby::view(*host, false, "x");
    CHECK(v.info.find("Ohne Fahrer: Bert, Carla") == 0);

    // The fourth state takes the earliest unseated joiner, then cycles through the others.
    player_lobby::cycle(*host, 3); // human
    player_lobby::cycle(*host, 3); // computer
    CHECK(player_lobby::cycle(*host, 3) == LobbySlotKind::Remote && host->slots()[3].peer == bertPeer);
    CHECK(player_lobby::cycle(*host, 3) == LobbySlotKind::Remote && host->slots()[3].peer == carlaPeer);
    CHECK(player_lobby::cycle(*host, 3) == LobbySlotKind::Open); // after the last: off
    for (int k = 0; k < 3; ++k) player_lobby::cycle(*host, 3);
    CHECK(host->slots()[3].peer == bertPeer);
    // Another driver: Bert is seated, so Carla is the only choice; after her, off.
    player_lobby::cycle(*host, 4);
    player_lobby::cycle(*host, 4);
    CHECK(player_lobby::cycle(*host, 4) == LobbySlotKind::Remote && host->slots()[4].peer == carlaPeer);
    CHECK(player_lobby::cycle(*host, 4) == LobbySlotKind::Open);
    player_lobby::cycle(*host, 4);
    player_lobby::cycle(*host, 4);
    player_lobby::cycle(*host, 4);
    CHECK(host->canStart() && player_lobby::unseated(*host).empty());
    // A third driver finds no free joiner: computer -> off.
    player_lobby::cycle(*host, 5);
    player_lobby::cycle(*host, 5);
    CHECK(player_lobby::cycle(*host, 5) == LobbySlotKind::Open);

    v = player_lobby::view(*host, false, "Neu");
    CHECK(v.network[3] && v.network[4] && v.pictures[3] == 1 && v.remote[3] == "Bert" && v.remote[4] == "Carla");
    CHECK(v.canStart && v.info == "Neu");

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
    CHECK(cv.active && cv.connected && !cv.canConnect && cv.ownSlot == 3 && cv.names[3] == "Bert (du)");
    CHECK(cv.network[3] && cv.network[4] && cv.pictures[2] == 2 && cv.pictures[0] == 0 && cv.names[0].empty());
    CHECK(cv.names[1] == "Helmut" && cv.info.find("Beigetreten") == 0);
    CHECK(player_lobby::clientView(c.get(), true).names[4] == "Carla (you)");

    // Carla leaves: her driver goes off and the start waits for nothing of hers.
    c.reset();
    CHECK(pump(*host, {b.get()}, [&] { return host->slots()[4].kind == LobbySlotKind::Open; }));
    CHECK(host->canStart());

    // Before a connection and after a refusal: the address fields, the star connects.
    cv = player_lobby::clientView(nullptr, false);
    CHECK(cv.active && !cv.connected && cv.canConnect && cv.info.empty() && cv.addressLabel == "Gastgeber:");
    CHECK(player_lobby::clientView(nullptr, true).nameLabel == "Your name:");
    auto other = LobbyClient::join("127.0.0.1", host->port(), ProtocolCodec::hello(board, towns, Edition::EnglishRetail, "x"),
                                   board, towns, error);
    CHECK(pump(*host, {other.get()}, [&] { return other->state() == LobbyClient::State::Refused; }));
    cv = player_lobby::clientView(other.get(), false);
    CHECK(!cv.connected && cv.canConnect && cv.info.find("Abgelehnt: ") == 0);
    std::string address;
    CHECK(LobbyScreen::appendAddress(address, "127.0.0.1:41997") && address == "127.0.0.1:41997");
    CHECK(!LobbyScreen::appendAddress(address, "xyz ") && address == "127.0.0.1:41997");
    address.clear();
    LobbyScreen::appendAddress(address, "[FE80::1]");
    CHECK(address == "[fe80::1]");
    address.assign(63, '1');
    LobbyScreen::appendAddress(address, "234");
    CHECK(address.size() == 64);

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
