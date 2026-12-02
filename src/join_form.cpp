// SPDX-License-Identifier: GPL-3.0-only
#include "join_form.hpp"

#include "lobby_screen.hpp"
#include "osk.hpp"

#include <algorithm>
#include <cstdlib>

namespace dtvr {

namespace {

constexpr size_t kPortDigits = 5;
constexpr size_t kAddressLimit = 64;

void appendDigits(std::string& port, const std::string& text) {
    for (char c : text)
        if (c >= '0' && c <= '9' && port.size() < kPortDigits) port += c;
}

} // namespace

void JoinForm::open(const std::string& address, uint16_t port, const std::string& name) {
    address_.clear();
    LobbyScreen::appendAddress(address_, address);
    port_ = std::to_string(port == 0 ? kDefaultPort : port);
    name_ = utf8Prefix(name, kPlayerNameMax);
    games_.clear();
    note_.clear();
    focus_ = RowKind::Field;
    field_ = kAddress;
    gameKey_.clear();
    button_ = kOk; // as the save dialog's opening (seg8:B253)
}

void JoinForm::setGames(std::vector<JoinGameRow> games, const std::string& note) {
    games_ = std::move(games);
    if (games_.size() > size_t(kGameRows)) games_.resize(size_t(kGameRows));
    note_ = note;
    if (focus_ != RowKind::Game) return;
    for (const JoinGameRow& g : games_)
        if (g.key == gameKey_ && g.selectable) return;
    focus_ = RowKind::Field; // the focused game went away (or cannot be joined now)
    field_ = kAddress;
    gameKey_.clear();
}

std::vector<JoinForm::Row> JoinForm::rows() const {
    std::vector<Row> out;
    if (games_.empty()) out.push_back({RowKind::Note, 0});
    for (size_t i = 0; i < games_.size(); ++i) out.push_back({RowKind::Game, int(i)});
    while (out.size() < size_t(kGameRows)) out.push_back({RowKind::Empty, 0});
    for (int f = kAddress; f <= kName; ++f) out.push_back({RowKind::Field, f});
    out.push_back({RowKind::Footer, 0});
    return out;
}

bool JoinForm::focusable(const Row& row) const {
    if (row.kind == RowKind::Note || row.kind == RowKind::Empty) return false;
    if (row.kind == RowKind::Game) return games_[size_t(row.index)].selectable;
    return true;
}

void JoinForm::focusOn(const Row& row) {
    focus_ = row.kind;
    if (row.kind == RowKind::Field) field_ = row.index;
    gameKey_ = row.kind == RowKind::Game ? games_[size_t(row.index)].key : std::string();
}

int JoinForm::focusRow() const {
    const std::vector<Row> list = rows();
    for (size_t i = 0; i < list.size(); ++i) {
        const Row& r = list[i];
        if (r.kind != focus_) continue;
        if (r.kind == RowKind::Field && r.index != field_) continue;
        if (r.kind == RowKind::Game && games_[size_t(r.index)].key != gameKey_) continue;
        return int(i);
    }
    return 0;
}

bool JoinForm::focusRowAt(int row) {
    const std::vector<Row> list = rows();
    if (row < 0 || row >= int(list.size()) || !focusable(list[size_t(row)])) return false;
    focusOn(list[size_t(row)]);
    return true;
}

const JoinGameRow* JoinForm::focusedGame() const {
    if (focus_ != RowKind::Game) return nullptr;
    for (const JoinGameRow& g : games_)
        if (g.key == gameKey_) return &g;
    return nullptr;
}

std::string& JoinForm::fieldRef(int field) {
    if (field == kPort) return port_;
    if (field == kName) return name_;
    return address_;
}

const std::string& JoinForm::field(int field) const {
    if (field == kPort) return port_;
    if (field == kName) return name_;
    return address_;
}

size_t JoinForm::fieldLimit(int field) const {
    if (field == kPort) return kPortDigits;
    if (field == kName) return kPlayerNameMax;
    return kAddressLimit;
}

JoinForm::Result JoinForm::key(Key key, int& sound) {
    sound = -1;
    switch (key) {
    case Key::Up:
    case Key::Down: { // the next row that takes the focus; no wrap-around (seg8:B578)
        const std::vector<Row> list = rows();
        const int step = key == Key::Up ? -1 : 1;
        for (int i = focusRow() + step; i >= 0 && i < int(list.size()); i += step)
            if (focusable(list[size_t(i)])) { focusOn(list[size_t(i)]); break; }
        return Result::None;
    }
    case Key::Left: button_ = kNo; return Result::None;
    case Key::Right: button_ = kOk; return Result::None;
    case Key::Return:
        // RECOMP (user decision 2026-12-02; the save dialog has no fields): Return in a field
        // goes on to the next row (Adresse -> Port -> Name -> the footer); on a game or the
        // footer it acts with the footer's choice (seg8:B578).
        if (fieldFocused()) return this->key(Key::Down, sound);
        if (button_ == kNo) return Result::Cancel;
        return focusedGame() ? Result::ConnectGame : Result::Connect;
    case Key::Escape: return Result::Cancel;
    case Key::Backspace:
        if (!fieldFocused()) return Result::Cancel; // the save dialog's Backspace (seg8:B578)
        sound = eraseNameChar(fieldRef(field_));
        return Result::None;
    }
    return Result::None;
}

bool JoinForm::type(const std::string& text) {
    if (!fieldFocused()) return false;
    switch (field_) {
    case kAddress: return LobbyScreen::appendAddress(address_, text);
    case kPort: {
        const size_t before = port_.size();
        appendDigits(port_, text);
        return port_.size() != before;
    }
    default: return appendNameText(name_, text, kPlayerNameMax) > 0;
    }
}

void JoinForm::setField(int field, const std::string& text) {
    if (field < kAddress || field > kName) return;
    std::string& value = fieldRef(field);
    value.clear();
    if (field == kAddress) LobbyScreen::appendAddress(value, text);
    else if (field == kPort) appendDigits(value, text);
    else appendNameText(value, text, kPlayerNameMax);
}

bool JoinForm::parsePort(const std::string& text, uint16_t& port) {
    if (text.empty() || text.size() > kPortDigits || text.find_first_not_of("0123456789") != std::string::npos)
        return false;
    const long value = std::strtol(text.c_str(), nullptr, 10);
    if (value < 1 || value > 65535) return false;
    port = uint16_t(value);
    return true;
}

bool JoinForm::target(std::string& address, uint16_t& port, std::string& error, bool english) const {
    uint16_t inAddress = 0;
    // A port written into the address ("a.b.c.d:p", "[v6]:p") belongs into the port field.
    const bool v6Port = address_.find("]:") != std::string::npos;
    const bool v4Port = address_.find('[') == std::string::npos && std::count(address_.begin(), address_.end(), ':') == 1;
    if (!LobbyScreen::parseAddress(address_, address, inAddress)) {
        error = english ? "This is no address (IPv4 or IPv6)." : "Das ist keine Adresse (IPv4 oder IPv6).";
        return false;
    }
    if (v6Port || v4Port) {
        error = english ? "Please write the port into the field Port." : "Den Port bitte in das Feld Port schreiben.";
        return false;
    }
    if (!parsePort(port_, port)) {
        error = english ? "The port must be a number from 1 to 65535." : "Der Port muss eine Zahl von 1 bis 65535 sein.";
        return false;
    }
    return true;
}

} // namespace dtvr
