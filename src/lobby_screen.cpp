// SPDX-License-Identifier: GPL-3.0-only
#include "lobby_screen.hpp"

#include "osk.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <cstdlib>

namespace dtvr {

namespace {

const std::string kAddressChars = "0123456789.:abcdef";
constexpr size_t kMaxAddress = 64;

bool addressChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '.' || c == ':'
           || c == '[' || c == ']';
}

} // namespace

void LobbyScreen::openHost() {
    mode_ = Mode::Host;
    focus_ = 0;
    notes_.clear();
}

void LobbyScreen::openJoin(const std::string& address) {
    mode_ = Mode::Address;
    focus_ = 0;
    address_ = address;
    notes_.clear();
}

std::string LobbyScreen::title() const {
    switch (mode_) {
    case Mode::Host: return english_ ? "Network game: host" : "Netzwerkspiel: Spiel eröffnen";
    case Mode::Address: case Mode::Client: return english_ ? "Network game: join" : "Netzwerkspiel: Spiel beitreten";
    case Mode::Paused: return english_ ? "Network game: a player is gone" : "Netzwerkspiel: ein Spieler fehlt";
    case Mode::Confirm: return english_ ? "Network game" : "Netzwerkspiel";
    case Mode::Closed: break;
    }
    return {};
}

std::string LobbyScreen::kindText(const LobbySlot& slot, const LobbyHost* host) const {
    switch (slot.kind) {
    case LobbySlotKind::Open: return english_ ? "open" : "offen";
    case LobbySlotKind::HostHuman: return english_ ? "player at the host" : "Spieler am Gastgeber";
    case LobbySlotKind::Computer: return english_ ? "computer" : "Computer";
    case LobbySlotKind::Waiting: return (english_ ? "waiting for " : "wartet auf ") + slot.name;
    case LobbySlotKind::Remote: {
        std::string who = "#" + std::to_string(slot.peer);
        if (host)
            for (const LobbyHost::Peer& p : host->peers())
                if (p.peer == slot.peer && !p.name.empty()) who = p.name;
        return (english_ ? "network player " : "Netzspieler ") + who;
    }
    }
    return {};
}

std::vector<LobbyScreen::Row> LobbyScreen::rows(const LobbyHost* host, const LobbyClient* client) const {
    std::vector<Row> out;
    using K = Row::Kind;
    const std::string driver = english_ ? "Driver " : "Fahrer ";
    if (mode_ == Mode::Paused) {
        out.push_back({K::Info, pausedSlot_, pausedName_ + (english_ ? " has lost the connection." : " hat die Verbindung verloren."), {}, false});
        if (!pauseAnswers_) return out; // a client's notice (protocol 24)
        out.push_back({K::GiveComputer, pausedSlot_, english_ ? "A computer drives on" : "Ein Computer fährt weiter", {}, true});
        out.push_back({K::GiveHost, pausedSlot_, english_ ? "I drive on for him" : "Ich fahre für ihn weiter", {}, true});
        return out;
    }
    if (mode_ == Mode::Confirm) {
        const bool close = confirm_ == Confirm::CloseLobby;
        out.push_back({K::Info, 0, close ? (english_ ? "Close the lobby? Every connection ends." : "Lobby schließen? Alle Verbindungen enden.")
                                         : (english_ ? "End the running game and start the network game?"
                                                     : "Laufendes Spiel beenden und das Netzspiel starten?"), {}, false});
        out.push_back({K::Yes, 0, english_ ? "Yes" : "Ja", {}, true});
        out.push_back({K::No, 0, english_ ? "No" : "Nein", {}, true});
        return out;
    }
    const std::string nameLabel = english_ ? "Your name" : "Dein Name";
    if (mode_ == Mode::Address) {
        out.push_back({K::Name, 0, nameLabel, name_, true});
        out.push_back({K::Address, 0, english_ ? "Address" : "Adresse", address_, true});
        out.push_back({K::Connect, 0, english_ ? "Connect" : "Verbinden", {}, !address_.empty()});
        out.push_back({K::Cancel, 0, english_ ? "Cancel" : "Abbrechen", {}, true});
        return out;
    }
    if (mode_ == Mode::Host) out.push_back({K::Name, 0, nameLabel, name_, true});
    const std::array<LobbySlot, kPlayerSlots>* slots = host ? &host->slots() : client ? &client->lobby().slots : nullptr;
    if (slots)
        for (int s = 0; s < kPlayerSlots; ++s) {
            const LobbySlot& slot = (*slots)[size_t(s)];
            std::string value = kindText(slot, host);
            if (slot.kind != LobbySlotKind::Open && slot.kind != LobbySlotKind::Remote && !slot.name.empty())
                value += " (" + slot.name + ")";
            if (client && slot.kind == LobbySlotKind::Remote && slot.peer == client->peer())
                value += english_ ? "  <- you" : "  <- du";
            out.push_back({K::Slot, s, driver + std::to_string(s + 1), value, host != nullptr});
        }
    if (host) {
        for (const LobbyHost::Peer& p : host->peers())
            if (p.state == LobbyHost::Peer::State::AwaitingApproval) {
                const std::string who = p.name.empty() ? "#" + std::to_string(p.peer) : p.name;
                out.push_back({K::Joiner, p.peer, who + (english_ ? " wants to join" : " möchte beitreten"),
                               english_ ? "Return: accept, Backspace: refuse" : "Eingabe: annehmen, Rücktaste: ablehnen",
                               true});
            }
        out.push_back({K::Start, 0, english_ ? "Start the game" : "Spiel starten", {}, host->canStart()});
    }
    out.push_back({K::Cancel, 0, english_ ? "Cancel" : "Abbrechen", {}, true});
    return out;
}

std::string LobbyScreen::status(const LobbyHost* host, const LobbyClient* client) const {
    if (mode_ == Mode::Paused && !pauseAnswers_)
        return english_ ? "The game waits until the host hands the driver to a computer or drives on for him."
                        : "Das Spiel wartet, bis der Gastgeber den Fahrer einem Computer gibt oder für ihn weiterfährt.";
    if (mode_ == Mode::Paused)
        return english_ ? "The game waits. A computer can take a driver over only at the start of his turn."
                        : "Das Spiel wartet. Ein Computer übernimmt einen Fahrer nur am Anfang seines Zuges.";
    if (host) {
        const std::string port = std::to_string(host->port());
        return english_ ? "Waiting for players on port " + port + ". Left / Right: who plays a driver."
                        : "Warte auf Mitspieler an Port " + port + ". Links / Rechts: wer einen Fahrer spielt.";
    }
    if (client) {
        using S = LobbyClient::State;
        switch (client->state()) {
        case S::Connecting: return english_ ? "Connecting ..." : "Verbinde ...";
        case S::WaitingApproval: return english_ ? "Waiting for the host to accept you." : "Warte auf die Zusage des Gastgebers.";
        case S::Joined: return english_ ? "Joined. The host assigns the drivers and starts." : "Beigetreten. Der Gastgeber verteilt die Fahrer und startet.";
        case S::Started: return english_ ? "The game starts." : "Das Spiel beginnt.";
        case S::Refused: return (english_ ? "Refused: " : "Abgelehnt: ") + client->reason();
        case S::Lost: return (english_ ? "Connection lost: " : "Verbindung verloren: ") + client->reason();
        }
    }
    if (mode_ == Mode::Address)
        return english_ ? "Type the host's address (IPv4 or IPv6, optionally :port; default port 41997)."
                        : "Adresse des Gastgebers eingeben (IPv4 oder IPv6, wahlweise :Port; Standard 41997).";
    return {};
}

LobbyScreen::Result LobbyScreen::cycleSlot(int slot, int delta, LobbyHost& host) {
    // The choices in order: open, the host's player, a computer, then each joined peer.
    struct Choice { LobbySlotKind kind; int peer; };
    std::vector<Choice> choices{{LobbySlotKind::Open, 0}, {LobbySlotKind::HostHuman, 0}, {LobbySlotKind::Computer, 0}};
    for (const LobbyHost::Peer& p : host.peers())
        if (p.state == LobbyHost::Peer::State::Joined) choices.push_back({LobbySlotKind::Remote, p.peer});
    const LobbySlot& now = host.slots()[size_t(slot)];
    int at = 0;
    for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i].kind == now.kind && (now.kind != LobbySlotKind::Remote || choices[i].peer == now.peer)) at = int(i);
    const int n = int(choices.size());
    const Choice c = choices[size_t(((at + delta) % n + n) % n)];
    host.setSlot(slot, c.kind, c.peer);
    return {};
}

LobbyScreen::Result LobbyScreen::input(Input in, LobbyHost* host, const LobbyClient* client, uint32_t nowMs) {
    Result r;
    const std::vector<Row> list = rows(host, client);
    if (list.empty()) return r;
    focus_ = std::clamp(focus_, 0, int(list.size()) - 1);
    const Row& row = list[size_t(focus_)];
    using K = Row::Kind;
    switch (in) {
    case Input::Up:
    case Input::Down:
        if (row.kind == K::Address) { // the pad's character wheel on the last character
            if (address_.empty()) address_ = "0";
            const size_t at = kAddressChars.find(address_.back());
            const int n = int(kAddressChars.size());
            const int next = at == std::string::npos ? 0 : (int(at) + (in == Input::Up ? 1 : n - 1)) % n;
            address_.back() = kAddressChars[size_t(next)];
            return r;
        }
        focus_ = (focus_ + (in == Input::Up ? int(list.size()) - 1 : 1)) % int(list.size());
        return r;
    case Input::Left:
    case Input::Right:
        if (row.kind == K::Slot && host) return cycleSlot(row.index, in == Input::Right ? 1 : -1, *host);
        if (row.kind == K::Address && in == Input::Right && address_.size() < 64) address_ += '0';
        return r;
    case Input::Erase:
        if (row.kind == K::Name) {
            if (!name_.empty()) {
                eraseNameChar(name_);
                if (host) host->setHostName(name_);
                r.kind = Result::Kind::NameChanged;
            }
            return r;
        }
        if (row.kind == K::Address && !address_.empty()) address_.pop_back();
        else if (row.kind == K::Joiner && host) host->approve(row.index, false, nowMs);
        return r;
    case Input::Back:
        if (mode_ == Mode::Paused) return r; // the paused game needs an answer
        if (mode_ == Mode::Confirm) { mode_ = before_; focus_ = 0; return r; } // No
        if (mode_ == Mode::Host && host && !host->peers().empty()) { openConfirm(Confirm::CloseLobby); return r; }
        r.kind = Result::Kind::Close;
        return r;
    case Input::Accept:
        if (!row.enabled) return r;
        switch (row.kind) {
        case K::Joiner: if (host) host->approve(row.index, true, nowMs); return r;
        case K::Start: r.kind = Result::Kind::Start; return r;
        case K::Cancel:
            if (mode_ == Mode::Host && host && !host->peers().empty()) { openConfirm(Confirm::CloseLobby); return r; }
            r.kind = Result::Kind::Close;
            return r;
        case K::Name: r.kind = Result::Kind::Keyboard; return r;
        case K::Yes:
            mode_ = before_;
            focus_ = 0;
            r.kind = confirm_ == Confirm::CloseLobby ? Result::Kind::Close : Result::Kind::StartConfirmed;
            return r;
        case K::No: mode_ = before_; focus_ = 0; return r;
        case K::Slot: if (host) return cycleSlot(row.index, 1, *host); return r;
        case K::Address:
        case K::Connect:
            if (parseAddress(address_, r.address, r.port)) r.kind = Result::Kind::Connect;
            else note(english_ ? "This is no address." : "Das ist keine Adresse.");
            return r;
        case K::Info: return r;
        case K::GiveComputer: r.kind = Result::Kind::GiveComputer; r.slot = row.index; return r;
        case K::GiveHost: r.kind = Result::Kind::GiveHost; r.slot = row.index; return r;
        }
    }
    return r;
}

LobbyScreen::Result LobbyScreen::type(const std::string& text, LobbyHost* host, const LobbyClient* client) {
    Result r;
    const std::vector<Row> list = rows(host, client);
    if (focus_ < 0 || focus_ >= int(list.size())) return r;
    if (list[size_t(focus_)].kind == Row::Kind::Name) { // SBINPUT's rules (src/osk.hpp)
        if (appendNameText(name_, text, kPlayerNameMax) > 0) {
            if (host) host->setHostName(name_);
            r.kind = Result::Kind::NameChanged;
        }
        return r;
    }
    if (list[size_t(focus_)].kind != Row::Kind::Address) return r;
    appendAddress(address_, text);
    return r;
}

bool LobbyScreen::appendAddress(std::string& address, const std::string& text) {
    bool added = false;
    for (char c : text)
        if (addressChar(c) && address.size() < kMaxAddress) {
            address += char(c >= 'A' && c <= 'F' ? c - 'A' + 'a' : c);
            added = true;
        }
    return added;
}

void LobbyScreen::setName(const std::string& name) { name_ = utf8Prefix(name, kPlayerNameMax); }

void LobbyScreen::openConfirm(Confirm what) {
    if (mode_ != Mode::Confirm) before_ = mode_;
    mode_ = Mode::Confirm;
    confirm_ = what;
    focus_ = 2; // No
}

bool LobbyScreen::parseAddress(const std::string& text, std::string& address, uint16_t& port) {
    port = kDefaultPort;
    std::string portText;
    if (!text.empty() && text[0] == '[') { // [v6] or [v6]:port
        const size_t close = text.find(']');
        if (close == std::string::npos) return false;
        address = text.substr(1, close - 1);
        if (close + 1 < text.size()) {
            if (text[close + 1] != ':') return false;
            portText = text.substr(close + 2);
        }
        if (close + 1 < text.size() && portText.empty()) return false; // "[v6]:" without a port
    } else if (std::count(text.begin(), text.end(), ':') == 1) { // v4:port
        const size_t colon = text.find(':');
        address = text.substr(0, colon);
        portText = text.substr(colon + 1);
        if (portText.empty()) return false; // "a.b.c.d:" without a port
    } else {
        address = text;
    }
    if (address.empty()) return false;
    in6_addr v6{};
    in_addr v4{};
    const bool numeric = inet_pton(AF_INET6, address.c_str(), &v6) == 1 || inet_pton(AF_INET, address.c_str(), &v4) == 1;
    if (!numeric) return false; // e.g. "1.2.3.4:5:6" or a name (no lookup)
    if (!portText.empty()) {
        if (portText.size() > 5 || portText.find_first_not_of("0123456789") != std::string::npos) return false;
        const long p = std::strtol(portText.c_str(), nullptr, 10);
        if (p < 1 || p > 65535) return false;
        port = uint16_t(p);
    }
    return true;
}

} // namespace dtvr
