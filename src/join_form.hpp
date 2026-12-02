// SPDX-License-Identifier: GPL-3.0-only
// The join dialog's content and input (no SDL). RECOMP ADDITION, not in rally.exe (user
// decision 2026-12-02): "Mehrspieler › Spiel beitreten" asks the host's address, its port
// and the own name in a dialog in the scheme of the save dialog (seg8:B157, src/save_view.hpp:
// header, strips KO_Z / KO_ZI, footer Nein / Ok). Rows: the three fields, then the footer.
// Keys as the save dialog (seg8:B578): Up / Down move between the rows, Left / Right choose
// Nein / Ok, Return acts with the footer's choice, Escape closes; in a field the typed text
// goes to it and Backspace erases (SBINPUT's rule, seg1:1FB3) instead of closing.
#pragma once

#include <cstdint>
#include <string>

namespace dtvr {

class JoinForm {
public:
    enum Row { kAddress = 0, kPort = 1, kName = 2, kFooter = 3 };
    enum Button { kOk = 6, kNo = 7 }; // the save dialog's DS:8D64 values (seg8:B253)
    enum class Result { None, Cancel, Connect };

    void open(const std::string& address, uint16_t port, const std::string& name);
    int row() const { return row_; }
    int button() const { return button_; }
    void setRow(int row);
    void setButton(int button) { button_ = button == kNo ? kNo : kOk; }
    bool fieldFocused() const { return row_ != kFooter; }
    const std::string& field(int row) const;
    size_t fieldLimit(int row) const; // characters (the on-screen keyboard's limit)

    enum class Key { Up, Down, Left, Right, Return, Escape, Backspace };
    // A key; `sound` the SBINPUT erase sound (8, or 7 with nothing to erase), else -1.
    Result key(Key key, int& sound);
    // Typed text into the focused field (address: digits . : a-f [ ]; port: digits; name:
    // SBINPUT's rules, src/osk.hpp); true when it changed.
    bool type(const std::string& text);
    // The on-screen keyboard's result for field `row` (the field's filter again).
    void setField(int row, const std::string& text);

    // The connection: false with the error text (German or English) when the address is
    // none, carries its own port, or the port is not 1..65535.
    bool target(std::string& address, uint16_t& port, std::string& error, bool english) const;
    // "1".."65535" without signs or spaces.
    static bool parsePort(const std::string& text, uint16_t& port);

private:
    std::string address_, port_, name_;
    int row_ = kAddress;
    int button_ = kOk;
};

} // namespace dtvr
