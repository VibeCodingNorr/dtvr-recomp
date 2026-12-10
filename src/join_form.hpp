// SPDX-License-Identifier: GPL-3.0-only
// The join dialog's content and input (no SDL). RECOMP ADDITION, not in rally.exe (user
// decision 2026-12-02): "Mehrspieler › Spiel beitreten" asks the host's address, its port
// and the own name in a dialog in the scheme of the save dialog (seg8:B157, src/save_view.hpp:
// header, strips KO_Z / KO_ZI, footer Nein / Ok). Rows: the games found on the LAN (like the
// save slots; src/lan_discovery.hpp) or a note while there are none, then the three fields,
// then the footer. Keys as the save dialog (seg8:B578): Up / Down move between the rows
// (games that cannot be joined and the note are skipped), Left / Right choose Nein / Ok,
// Return in a field goes on to the next row, on a game or the footer it acts with the
// footer's choice (Ok on a game: join it; on the footer: the fields),
// Escape closes; in a field the typed text goes to it and Backspace erases (SBINPUT's rule,
// seg1:1FB3) instead of closing.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dtvr {

struct JoinGameRow {
    std::string key;     // address and port: keeps the focus across refreshes
    std::string label;   // "Helmut Pohl – 3 Fahrer frei – 192.168.0.7"
    std::string address;
    uint16_t port = 0;
    bool selectable = true;
    uint64_t session = 0; // a running game's session (recomp, rejoin.hpp): the stored credential
};

class JoinForm {
public:
    enum Field { kAddress = 0, kPort = 1, kName = 2 };
    enum Button { kOk = 6, kNo = 7 }; // the save dialog's DS:8D64 values (seg8:B253)
    enum class Result { None, Cancel, Connect, ConnectGame };
    enum class RowKind { Game, Note, Empty, Field, Footer };
    // The games' part always has this many rows (the note and empty strips fill it), so the
    // dialog keeps its height when games come and go.
    static constexpr int kGameRows = 4;
    struct Row { RowKind kind; int index; }; // Game: the game; Field: the Field

    void open(const std::string& address, uint16_t port, const std::string& name);
    // The games found (at most kGameRows are kept) and the note shown while there is none.
    void setGames(std::vector<JoinGameRow> games, const std::string& note);
    const std::vector<JoinGameRow>& games() const { return games_; }
    const std::string& note() const { return note_; }

    std::vector<Row> rows() const;
    int focusRow() const;              // index in rows()
    bool focusRowAt(int row);          // a click: false for a row that takes no focus
    bool fieldFocused() const { return focus_ == RowKind::Field; }
    int focusedField() const { return fieldFocused() ? field_ : -1; }
    bool footerFocused() const { return focus_ == RowKind::Footer; }
    const JoinGameRow* focusedGame() const;
    int button() const { return button_; }
    void setButton(int button) { button_ = button == kNo ? kNo : kOk; }
    const std::string& field(int field) const;
    size_t fieldLimit(int field) const; // characters (the on-screen keyboard's limit)

    enum class Key { Up, Down, Left, Right, Return, Escape, Backspace };
    // A key; `sound` the SBINPUT erase sound (8, or 7 with nothing to erase), else -1.
    Result key(Key key, int& sound);
    // Typed text into the focused field (address: digits . : a-f [ ]; port: digits; name:
    // SBINPUT's rules, src/osk.hpp); true when it changed.
    bool type(const std::string& text);
    // The on-screen keyboard's result for `field` (the field's filter again).
    void setField(int field, const std::string& text);

    // The connection from the fields: false with the error text (German or English) when
    // the address is none, carries its own port, or the port is not 1..65535.
    bool target(std::string& address, uint16_t& port, std::string& error, bool english) const;
    // "1".."65535" without signs or spaces.
    static bool parsePort(const std::string& text, uint16_t& port);

private:
    bool focusable(const Row& row) const;
    void focusOn(const Row& row);
    std::string& fieldRef(int field);

    std::string address_, port_, name_;
    std::vector<JoinGameRow> games_;
    std::string note_;
    RowKind focus_ = RowKind::Field;
    int field_ = kAddress;
    std::string gameKey_;
    int button_ = kOk;
};

} // namespace dtvr
