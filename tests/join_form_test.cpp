// SPDX-License-Identifier: GPL-3.0-only
// Tests of the join dialog's content (src/join_form.hpp, recomp): the port's validation,
// the fields' filters, the rows and footer keys of the save dialog's scheme, the target.
#include "join_form.hpp"

#include "net_transport.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    // The port: 1..65535, digits only.
    uint16_t port = 0;
    CHECK(JoinForm::parsePort("41997", port) && port == 41997);
    CHECK(JoinForm::parsePort("1", port) && port == 1);
    CHECK(JoinForm::parsePort("65535", port) && port == 65535);
    CHECK(JoinForm::parsePort("00080", port) && port == 80);
    for (const char* bad : {"", "0", "65536", "99999", "123456", "-1", "+80", " 80", "80 ", "8a", "0x50"})
        CHECK(!JoinForm::parsePort(bad, port));

    JoinForm f;
    f.open("", 0, "Helmut Pohl");
    CHECK(f.field(JoinForm::kPort) == "41997" && f.focusedField() == JoinForm::kAddress && f.button() == JoinForm::kOk);
    CHECK(f.field(JoinForm::kName) == "Helmut Pohl");
    // The address takes digits, '.', ':', a-f (lower-cased) and brackets only.
    CHECK(f.type("192.168.0.7") && !f.type("xyz ") && f.field(JoinForm::kAddress) == "192.168.0.7");
    int sound = -1;
    // Down to the port: digits only, five at most; Backspace erases with SBINPUT's sounds.
    f.key(JoinForm::Key::Down, sound);
    CHECK(f.focusedField() == JoinForm::kPort);
    for (int i = 0; i < 5; ++i) f.key(JoinForm::Key::Backspace, sound);
    CHECK(f.field(JoinForm::kPort).empty() && sound == 8);
    f.key(JoinForm::Key::Backspace, sound);
    CHECK(sound == 7); // nothing to erase
    CHECK(f.type("5a0:0-0") && f.field(JoinForm::kPort) == "5000");
    f.type("123");
    CHECK(f.field(JoinForm::kPort) == "50001"); // five digits
    // Rows stop at the address and the footer; Backspace on the footer closes (seg8:B578).
    for (int i = 0; i < 5; ++i) f.key(JoinForm::Key::Down, sound);
    CHECK(f.footerFocused() && !f.fieldFocused());
    CHECK(f.key(JoinForm::Key::Backspace, sound) == JoinForm::Result::Cancel);
    for (int i = 0; i < 5; ++i) f.key(JoinForm::Key::Up, sound);
    CHECK(f.focusedField() == JoinForm::kAddress);
    // Return in a field goes on to the next row (recomp); on the footer it acts with its
    // choice: Ok connects, Nein (Left) cancels; Escape cancels.
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::None && f.focusedField() == JoinForm::kPort);
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::None && f.focusedField() == JoinForm::kName);
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::None && f.footerFocused());
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::Connect);
    f.key(JoinForm::Key::Left, sound);
    CHECK(f.button() == JoinForm::kNo && f.key(JoinForm::Key::Return, sound) == JoinForm::Result::Cancel);
    for (int i = 0; i < 5; ++i) f.key(JoinForm::Key::Up, sound);
    f.key(JoinForm::Key::Right, sound);
    CHECK(f.key(JoinForm::Key::Escape, sound) == JoinForm::Result::Cancel);

    // The target: address and port, or the error.
    std::string address, error;
    CHECK(f.target(address, port, error, false) && address == "192.168.0.7" && port == 50001);
    f.setField(JoinForm::kPort, "0");
    CHECK(!f.target(address, port, error, false) && error.find("1 bis 65535") != std::string::npos);
    f.setField(JoinForm::kPort, "70000x");
    CHECK(f.field(JoinForm::kPort) == "70000" && !f.target(address, port, error, true)
          && error.find("1 to 65535") != std::string::npos);
    f.setField(JoinForm::kPort, "41997");
    f.setField(JoinForm::kAddress, "192.168.0.7:5000");
    CHECK(!f.target(address, port, error, false) && error.find("Feld Port") != std::string::npos);
    f.setField(JoinForm::kAddress, "[FE80::1]:5000");
    CHECK(f.field(JoinForm::kAddress) == "[fe80::1]:5000" && !f.target(address, port, error, false));
    f.setField(JoinForm::kAddress, "fe80::1");
    CHECK(f.target(address, port, error, false) && address == "fe80::1" && port == 41997); // bare IPv6
    f.setField(JoinForm::kAddress, "[fe80::1]");
    CHECK(f.target(address, port, error, false) && address == "fe80::1");
    f.setField(JoinForm::kAddress, "");
    CHECK(!f.target(address, port, error, false) && error.find("keine Adresse") != std::string::npos);
    f.setField(JoinForm::kAddress, "1.2.3");
    CHECK(!f.target(address, port, error, false));
    // The name: SBINPUT's rules, 18 characters.
    f.setField(JoinForm::kName, "Ein sehr langer Fahrername");
    CHECK(f.field(JoinForm::kName).size() == 18 && f.fieldLimit(JoinForm::kName) == 18);
    CHECK(f.fieldLimit(JoinForm::kPort) == 5 && f.fieldLimit(JoinForm::kAddress) == 64);
    // A new opening keeps the given values and starts on the address and Ok.
    f.open("10.0.0.1", 5000, "Bert");
    CHECK(f.field(JoinForm::kAddress) == "10.0.0.1" && f.field(JoinForm::kPort) == "5000" && f.focusedField() == 0);

    // The LAN games: rows before the fields; the note while there are none (no focus).
    using RK = JoinForm::RowKind;
    f.setGames({}, "Suche ...");
    CHECK(f.rows().size() == 8 && f.rows()[0].kind == RK::Note && f.rows()[3].kind == RK::Empty && f.focusRow() == 4);
    f.key(JoinForm::Key::Up, sound);
    CHECK(f.focusedField() == JoinForm::kAddress); // the note takes no focus
    CHECK(!f.focusRowAt(0) && f.focusedField() == JoinForm::kAddress);
    f.setGames({{"a:41997", "Anna", "192.168.0.2", 41997, true}, {"b:41997", "Bert (andere Ausgabe)", "192.168.0.3", 41997, false},
                {"c:5000", "Carla", "192.168.0.4", 5000, true}},
               "");
    CHECK(f.rows().size() == 8 && f.rows()[0].kind == RK::Game && f.rows()[3].kind == RK::Empty
          && f.rows()[4].kind == RK::Field); // the same height with games
    CHECK(!f.focusRowAt(3)); // an empty strip takes no focus
    f.key(JoinForm::Key::Up, sound);
    CHECK(f.focusedGame() && f.focusedGame()->key == "c:5000"); // Bert cannot be joined: skipped
    f.key(JoinForm::Key::Up, sound);
    CHECK(f.focusedGame() && f.focusedGame()->key == "a:41997");
    f.key(JoinForm::Key::Up, sound);
    CHECK(f.focusedGame()->key == "a:41997" && f.focusRow() == 0); // no wrap-around
    CHECK(!f.type("1.2") && f.field(JoinForm::kAddress) == "10.0.0.1"); // a game takes no text
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::ConnectGame);
    CHECK(!f.focusRowAt(1) && f.focusedGame()->key == "a:41997"); // a click on Bert: nothing
    // A refresh keeps the focused game wherever it moves; when it goes, the address takes it.
    f.setGames({{"z:41997", "Zora", "192.168.0.9", 41997, true}, {"a:41997", "Anna", "192.168.0.2", 41997, true}}, "");
    CHECK(f.focusedGame() && f.focusedGame()->key == "a:41997" && f.focusRow() == 1);
    f.setGames({{"z:41997", "Zora", "192.168.0.9", 41997, true}}, "");
    CHECK(!f.focusedGame() && f.focusedField() == JoinForm::kAddress);
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::None && f.focusedField() == JoinForm::kPort);
    for (int i = 0; i < 3; ++i) f.key(JoinForm::Key::Down, sound);
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::Connect); // the footer: the fields
    f.focusRowAt(0);
    f.key(JoinForm::Key::Left, sound); // Nein chosen: Return cancels even on a game
    CHECK(f.key(JoinForm::Key::Return, sound) == JoinForm::Result::Cancel);
    CHECK(f.key(JoinForm::Key::Backspace, sound) == JoinForm::Result::Cancel); // Backspace on a game closes
    std::vector<JoinGameRow> many;
    for (int i = 0; i < 6; ++i) many.push_back({std::to_string(i), "G", "10.0.0.1", 41997, true});
    f.setGames(many, "");
    CHECK(f.games().size() == 4 && f.rows().size() == 8); // at most kGameRows

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
