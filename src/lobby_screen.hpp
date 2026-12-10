// SPDX-License-Identifier: GPL-3.0-only
// The lobby window's content and input (no SDL; recomp, not in rally.exe; docs/architecture.md
// "Stand B3"). Rows like PLAYER's slots: eight drivers with what plays them, the joiners
// waiting for the host's confirmation, Start and Cancel; for joining an address row and
// Connect. Keyboard, pad (its keys: arrows, Return, Backspace, Escape) and mouse share the
// inputs. The pad edits the address on its row: Up / Down change the character before the
// caret through the digits, '.', ':' and a-f, Right appends one, Backspace removes one.
// Texts German or English after the edition (our own, like the recomp menu's).
#pragma once

#include "lobby.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dtvr {

class LobbyScreen {
public:
    enum class Mode { Closed, Address, Host, Client, Paused, Confirm };
    enum class Input { Up, Down, Left, Right, Accept, Back, Erase };
    struct Row {
        enum class Kind { Slot, Joiner, Start, Address, Connect, Cancel, Info, GiveComputer, GiveHost, Name, Yes, No }
            kind = Kind::Info;
        int index = 0;       // Slot: the slot; Joiner: the peer
        std::string label, value;
        bool enabled = true;
    };
    struct Result {
        // Keyboard: the on-screen keyboard for the name (pad A / Return on the name row);
        // NameChanged: the name was edited; StartConfirmed: Start over a running game, said Yes.
        enum class Kind { None, Close, Connect, Start, GiveComputer, GiveHost, Keyboard, NameChanged, StartConfirmed }
            kind = Kind::None;
        int slot = -1; // GiveComputer / GiveHost
        std::string address;
        uint16_t port = kDefaultPort;
    };

    void setEnglish(bool english) { english_ = english; }
    bool english() const { return english_; }
    void openHost();
    void openJoin(const std::string& address);
    void showClient() { mode_ = Mode::Client; focus_ = 0; } // after Connect
    void close() { mode_ = Mode::Closed; }
    // The host's question when a network player's connection is gone (stage B4b): a
    // computer takes his driver over, or the host's user plays it on. `answers` false: a
    // client's notice that the game waits for that answer (protocol 24), without the choices.
    void openPause(int slot, const std::string& name, bool answers = true) {
        mode_ = Mode::Paused;
        pausedSlot_ = slot;
        pausedName_ = name;
        pauseAnswers_ = answers;
        notes_.clear();
        focus_ = answers ? 1 : 0;
    }
    bool pauseAnswers() const { return pauseAnswers_; }
    int pausedSlot() const { return pausedSlot_; }
    Mode mode() const { return mode_; }
    bool isOpen() const { return mode_ != Mode::Closed; }

    // The rows for the current lobby (host or client may be null in other modes).
    std::vector<Row> rows(const LobbyHost* host, const LobbyClient* client) const;
    std::string title() const;
    std::string status(const LobbyHost* host, const LobbyClient* client) const;
    int focus() const { return focus_; }
    void setFocus(int row) { focus_ = row; }

    Result input(Input in, LobbyHost* host, const LobbyClient* client, uint32_t nowMs);
    // Characters typed on the keyboard: the name row (SBINPUT's rules, src/osk.hpp) or the
    // address row (digits, '.', ':', a-f, '[', ']'). NameChanged when the name changed.
    Result type(const std::string& text, LobbyHost* host, const LobbyClient* client);
    const std::string& name() const { return name_; }
    void setName(const std::string& name);
    // Yes / No in the lobby's style: closing a lobby with connections, starting over a game.
    enum class Confirm { CloseLobby, StartOverGame };
    void openConfirm(Confirm what);
    const std::string& address() const { return address_; }
    void note(const std::string& text) { notes_.push_back(text); if (notes_.size() > 3) notes_.erase(notes_.begin()); }
    const std::vector<std::string>& notes() const { return notes_; }
    void clearNotes() { notes_.clear(); }

    // The address characters of `text` (digits, '.', ':', a-f lower-cased, '[', ']') appended
    // up to 64 characters; true when one was added.
    static bool appendAddress(std::string& address, const std::string& text);
    // "a.b.c.d", "a.b.c.d:port", "[v6]:port" or a bare IPv6 address; false when malformed.
    static bool parseAddress(const std::string& text, std::string& address, uint16_t& port);

private:
    std::string kindText(const LobbySlot& slot, const LobbyHost* host) const;
    Result cycleSlot(int slot, int delta, LobbyHost& host);

    Mode mode_ = Mode::Closed;
    bool english_ = false;
    int focus_ = 0;
    std::string address_;
    std::vector<std::string> notes_;
    int pausedSlot_ = -1;
    std::string pausedName_;
    bool pauseAnswers_ = true; // the host's question (false: a client's notice)
    std::string name_;
    Mode before_ = Mode::Closed;     // the mode a confirmation returns to
    Confirm confirm_ = Confirm::CloseLobby;
};

} // namespace dtvr
