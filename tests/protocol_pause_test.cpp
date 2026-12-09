// SPDX-License-Identifier: GPL-3.0-only
// Protocol 24 (round mp-net-parity8): the host's Show carries the slots whose network player's
// connection is gone (ShowState::lostSlots); a client shows the host's pause without its
// answers (LobbyScreen::openPause(..., false)).
#include "board.hpp"
#include "lobby_screen.hpp"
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
    CHECK(kProtocolVersion >= 24); // 28: the owner's MAIN1 chain shared (owner_windows_test.cpp)
    { // every bit pattern goes through; protocol 29's scene notice and start (8 bytes) follow it
        for (int bits : {0, 1, 0x0C, 0x80, 0xFF}) {
            ShowState s;
            s.lostSlots = uint8_t(bits);
            const std::vector<uint8_t> frame = ProtocolCodec::encode(ShowMessage{s});
            CHECK(frame.size() > 9 && frame[frame.size() - 9] == uint8_t(bits));
            Message out;
            CHECK(decodeFrame(frame, out) && std::get<ShowMessage>(out).show == s);
        }
        ShowState a, b;
        b.lostSlots = 4;
        CHECK(!(a == b));
    }
    { // a Show of protocol 23 (without the byte) and one with a byte too many are refused
        ShowState s;
        s.lostSlots = 2;
        std::vector<uint8_t> frame = ProtocolCodec::encode(ShowMessage{s});
        Message out;
        std::vector<uint8_t> shorter = frame;
        shorter.pop_back();
        CHECK(!decodeFrame(shorter, out));
        std::vector<uint8_t> longer = frame;
        longer.push_back(0);
        CHECK(!decodeFrame(longer, out));
    }
    { // the host's question: its two answers
        LobbyScreen host;
        host.openPause(2, "Carl");
        const auto rows = host.rows(nullptr, nullptr);
        CHECK(host.pauseAnswers() && rows.size() == 3 && rows[1].kind == LobbyScreen::Row::Kind::GiveComputer);
        CHECK(host.status(nullptr, nullptr).find("Ein Computer") != std::string::npos);
    }
    { // a client's notice: no answers, Back keeps it, Accept does nothing
        LobbyScreen client;
        client.openPause(3, "Carl", false);
        const auto rows = client.rows(nullptr, nullptr);
        CHECK(!client.pauseAnswers() && rows.size() == 1 && rows[0].label.find("Carl") == 0);
        CHECK(client.status(nullptr, nullptr).find("Gastgeber") != std::string::npos);
        for (auto in : {LobbyScreen::Input::Back, LobbyScreen::Input::Accept, LobbyScreen::Input::Down,
                        LobbyScreen::Input::Up}) {
            const auto r = client.input(in, nullptr, nullptr, 0);
            CHECK(r.kind == LobbyScreen::Result::Kind::None && client.mode() == LobbyScreen::Mode::Paused);
        }
        client.openPause(3, "Carl"); // the host's again
        CHECK(client.pauseAnswers() && client.rows(nullptr, nullptr).size() == 3);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
