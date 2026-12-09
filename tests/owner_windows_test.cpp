// SPDX-License-Identifier: GPL-3.0-only
// Protocol 28 (round mp-net-parity12, user decision 2026-12-09): the input owner's MAIN1, save
// dialog, options and quit question shown on every machine (src/owner_windows.hpp): the view
// of another machine, the owner's eight switches on the wire, the host's save slot labels and
// the input kinds Options (key 0) and SaveLabels (nine labels). Protocol 26: PostedClose with
// key 0 only.
#include "board.hpp"
#include "owner_windows.hpp"
#include "protocol.hpp"
#include "settings.hpp"

#include <cstdio>
#include <stdexcept>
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

bool roundTrip(const InputMessage& m) {
    Message out;
    return decodeFrame(ProtocolCodec::encode(m), out) && std::get<InputMessage>(out) == m;
}

} // namespace

int main() {
    CHECK(kProtocolVersion >= 28);
    { // the switches: two bits each, Joystick 0-2, the others 0-1
        std::array<int, Settings::kCount> v{1, 0, 1, 0, 0, 1, 1, 2};
        const uint16_t packed = packSwitches(v);
        CHECK(switchesValid(packed) && unpackSwitches(packed) == v);
        CHECK(switchesValid(packSwitches(Settings{}.value)) && unpackSwitches(packSwitches(Settings{}.value)) == Settings{}.value);
        CHECK(!switchesValid(uint16_t(2u << (2 * Settings::Wave))));   // Wave has two states
        CHECK(!switchesValid(uint16_t(3u << (2 * Settings::Joystick)))); // Joystick three
        CHECK(switchesValid(uint16_t(2u << (2 * Settings::Joystick))));
    }
    { // another machine's view: MAIN1 opened by the owner's replayed Hauptmenü
        OwnerWindows w;
        CHECK(!w.viewing() && !w.question());
        w.opened(3);
        CHECK(w.viewing() && w.owner() == 3);
        w.update(true); // MAIN1, the save dialog or the options still open
        CHECK(w.viewing());
        w.update(false); // all closed (Weiter spielen, the save dialog or the options closed)
        CHECK(!w.viewing());
    }
    { // his quit question of 1064: No opens MAIN1 again, Yes does not; Q's never
        OwnerWindows w;
        w.opened(2);
        w.questionAsked(2, true);
        w.update(false); // MAIN1 closed for the question: the question is still his
        CHECK(w.viewing() && w.question());
        CHECK(w.answered(false) && !w.question()); // No: MAIN1 again (seg4:0851)
        w.update(true);
        CHECK(w.viewing());
        w.questionAsked(2, true);
        CHECK(!w.answered(true)); // Yes: the owner leaves, nothing opens here
        w.update(false);
        CHECK(!w.viewing());
        w.questionAsked(5, false); // Q in the main window
        CHECK(!w.answered(false));
    }
    { // the owner's machine is gone: his windows go with it
        OwnerWindows w;
        CHECK(!w.lostWith(0xFF));
        w.opened(4);
        CHECK(!w.lostWith(1u << 3) && w.lostWith(1u << 4) && w.lostWith(0xFF));
        w.reset();
        CHECK(!w.viewing() && !w.lostWith(0xFF));
    }
    { // the wire: every input carries the owner's switches and whether the host sent it
        InputMessage key;
        key.slot = 2;
        key.kind = InputKind::KeyDown;
        key.key = 0x40000040; // F7: OPTION's seventh switch (seg1:B60A)
        key.revision = 41;
        key.field = 193;
        key.options = packSwitches(std::array<int, Settings::kCount>{1, 1, 0, 1, 1, 0, 1, 2});
        key.fromHost = true;
        CHECK(roundTrip(key));
        InputMessage bad = key;
        bad.options = uint16_t(3u << (2 * Settings::Joystick));
        Message out;
        CHECK(!decodeFrame(ProtocolCodec::encode(bad), out));

        InputMessage options; // his options opened again with his switches
        options.slot = 1;
        options.kind = InputKind::Options;
        options.options = key.options;
        CHECK(roundTrip(options));
        options.key = 1066;
        CHECK(!decodeFrame(ProtocolCodec::encode(options), out));

        InputMessage labels; // the host's nine save slot labels, a foreign mark per slot
        labels.slot = 0;
        labels.kind = InputKind::SaveLabels;
        labels.fromHost = true;
        labels.key = (1 << 3) | (1 << 8);
        for (int i = 0; i < 9; ++i) labels.texts.push_back(i == 3 ? "[US] March (1) - Bert" : "leer");
        CHECK(roundTrip(labels));
        labels.key = 1 << 9; // no tenth slot
        CHECK(!decodeFrame(ProtocolCodec::encode(labels), out));
        labels.key = 0;
        labels.texts.pop_back(); // eight labels: refused before it goes out
        bool thrown = false;
        try { ProtocolCodec::encode(labels); } catch (const std::length_error&) { thrown = true; }
        CHECK(thrown);
        key.texts = {"x"}; // texts only with SaveLabels
        thrown = false;
        try { ProtocolCodec::encode(key); } catch (const std::length_error&) { thrown = true; }
        CHECK(thrown);
    }
    { // protocol 26: the owner's posted close of his settled forced sale, key 0 only
        InputMessage posted;
        posted.slot = 2;
        posted.kind = InputKind::PostedClose;
        posted.revision = 12;
        CHECK(roundTrip(posted));
        posted.key = 8;
        Message out;
        CHECK(!decodeFrame(ProtocolCodec::encode(posted), out));
        std::vector<uint8_t> frame = ProtocolCodec::encode(InputMessage{});
        frame[4 + 1 + 1] = kInputKinds; // no such kind
        CHECK(!decodeFrame(frame, out));
    }
    { // round mp-net-parity13: the keys 1-4 (seg6:0DA0): pause n and MEMO 35 + n; replayed, the memo only
        for (int key = '1'; key <= '4'; ++key) {
            const PauseKey own = pauseKey(key, false);
            CHECK(own.pause == key - '1' && own.memo == 35 + own.pause && own.setsPause);
            const PauseKey shown = pauseKey(key, true);
            CHECK(shown.pause == own.pause && shown.memo == own.memo && !shown.setsPause);
        }
    }
    { // this machine's own quit question stands apart in a network game and takes only its input
        CHECK(ownQuestionApart(true, false));   // desktop close, Alt+F4, the recomp menu
        CHECK(!ownQuestionApart(true, true));   // the owner's Q / 1064: shared
        CHECK(!ownQuestionApart(false, false)); // one machine: the message window's question
        CHECK(ownQuestionTakes(true, false));
        CHECK(!ownQuestionTakes(true, true)); // an owner's replayed key goes to the shared windows
        CHECK(!ownQuestionTakes(false, false));
    }
    { // protocol 29: the host window's event scene (notice, start) on the wire
        CHECK(kProtocolVersion >= 29);
        ShowState s;
        s.sceneNotice = 57;
        s.sceneStart = 123456;
        Message out;
        CHECK(decodeFrame(ProtocolCodec::encode(ShowMessage{s}), out) && std::get<ShowMessage>(out).show == s);
        ShowState none;
        CHECK(none.sceneNotice == -1 && !(none == s));
        CHECK(decodeFrame(ProtocolCodec::encode(ShowMessage{none}), out) && std::get<ShowMessage>(out).show == none);
        s.sceneNotice = -2;
        bool thrown = false;
        try { ProtocolCodec::encode(ShowMessage{s}); } catch (const std::length_error&) { thrown = true; }
        CHECK(thrown);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
