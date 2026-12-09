// SPDX-License-Identifier: GPL-3.0-only
// Protocol 25 (round mp-net-parity9): the input owner's MAIN1 in a network game. The owner's
// machine tells the others when his MAIN1 chain ends (InputKind::MainMenu: 0 back in the game,
// 1066 SELPLAYER); the others hold their turn menu ONFIELD until then (src/main_menu_follow.hpp).
// Protocol 26 (round mp-net-parity10): InputKind::PostedClose, the owner's posted VK_BACK of his
// settled forced sale, decoded with key 0 only.
#include "board.hpp"
#include "main_menu_follow.hpp"
#include "protocol.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

bool decodeFrame(const std::vector<uint8_t>& frame, Message& out) {
    const Board board{};
    const std::vector<Town> towns;
    std::string error;
    return frame.size() > 4 && ProtocolCodec::decode(std::vector<uint8_t>(frame.begin() + 4, frame.end()), board, towns, out, error);
}

} // namespace

int main() {
    CHECK(kProtocolVersion >= 25);
    { // the owner's side: Hauptmenü, then back (Weiter spielen, the save dialog closed ...)
        MainMenuChain chain;
        CHECK(!chain.ended(false)); // no chain: nothing to tell
        chain.opened();
        CHECK(chain.active() && !chain.ended(true)); // MAIN1 or its own window still open
        CHECK(chain.ended(false) && !chain.active());
        CHECK(!chain.ended(false)); // told once
        chain.opened(); // Mitspieler: SELPLAYER ends the chain, told as 1066
        CHECK(chain.players() && !chain.active() && !chain.ended(false));
        CHECK(!chain.players()); // Mitspieler without MAIN1 before: nothing to tell
        chain.opened();
        chain.reset();
        CHECK(!chain.ended(false));
    }
    { // another machine's side: the turn menu waits for this owner's turn only
        MainMenuFollow follow;
        CHECK(!follow.holds(1, 7));
        follow.ownerOpened(1, 7);
        CHECK(follow.holds(1, 7));
        CHECK(!follow.holds(1, 8)); // the turn is over
        CHECK(!follow.holds(2, 7)); // another player's input is taken
        follow.ownerLeft();
        CHECK(!follow.holds(1, 7));
        follow.ownerOpened(1, 7);
        follow.reset(); // the owner's machine is gone
        CHECK(!follow.holds(1, 7));
    }
    { // the input: kind 6 with 0 or 1066; other values and kinds past it are refused
        for (int value : {MainMenuFollow::kBack, MainMenuFollow::kPlayers}) {
            InputMessage m;
            m.slot = 2;
            m.kind = InputKind::MainMenu;
            m.key = value;
            m.revision = 41;
            m.field = 193;
            m.notice = -1;
            Message out;
            CHECK(decodeFrame(ProtocolCodec::encode(m), out) && std::get<InputMessage>(out) == m);
        }
        InputMessage bad;
        bad.kind = InputKind::MainMenu;
        bad.key = 1062; // Spiel speichern is no window of the game
        Message out;
        CHECK(!decodeFrame(ProtocolCodec::encode(bad), out));
        { // protocol 26: the owner's posted close of his settled forced sale, key 0 only
            CHECK(kProtocolVersion >= 26);
            InputMessage posted;
            posted.slot = 2;
            posted.kind = InputKind::PostedClose;
            posted.revision = 12;
            CHECK(decodeFrame(ProtocolCodec::encode(posted), out) && std::get<InputMessage>(out) == posted);
            posted.key = 8;
            CHECK(!decodeFrame(ProtocolCodec::encode(posted), out));
        }
        std::vector<uint8_t> frame = ProtocolCodec::encode(InputMessage{});
        frame[4 + 1 + 1] = kInputKinds; // no such kind
        CHECK(!decodeFrame(frame, out));
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
