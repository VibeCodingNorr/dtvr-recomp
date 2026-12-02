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
    row_ = kAddress;
    button_ = kOk; // as the save dialog's opening (seg8:B253)
}

void JoinForm::setRow(int row) { row_ = std::clamp(row, int(kAddress), int(kFooter)); }

const std::string& JoinForm::field(int row) const {
    if (row == kPort) return port_;
    if (row == kName) return name_;
    return address_;
}

size_t JoinForm::fieldLimit(int row) const {
    if (row == kPort) return kPortDigits;
    if (row == kName) return kPlayerNameMax;
    return kAddressLimit;
}

JoinForm::Result JoinForm::key(Key key, int& sound) {
    sound = -1;
    switch (key) {
    case Key::Up: setRow(row_ - 1); return Result::None;
    case Key::Down: setRow(row_ + 1); return Result::None;
    case Key::Left: button_ = kNo; return Result::None;
    case Key::Right: button_ = kOk; return Result::None;
    case Key::Return: return button_ == kNo ? Result::Cancel : Result::Connect;
    case Key::Escape: return Result::Cancel;
    case Key::Backspace:
        if (row_ == kFooter) return Result::Cancel; // the save dialog's Backspace (seg8:B578)
        sound = eraseNameChar(row_ == kAddress ? address_ : row_ == kPort ? port_ : name_);
        return Result::None;
    }
    return Result::None;
}

bool JoinForm::type(const std::string& text) {
    switch (row_) {
    case kAddress: return LobbyScreen::appendAddress(address_, text);
    case kPort: {
        const size_t before = port_.size();
        appendDigits(port_, text);
        return port_.size() != before;
    }
    case kName: return appendNameText(name_, text, kPlayerNameMax) > 0;
    default: return false;
    }
}

void JoinForm::setField(int row, const std::string& text) {
    const int keep = row_;
    row_ = row;
    if (row == kAddress) address_.clear();
    else if (row == kPort) port_.clear();
    else if (row == kName) name_.clear();
    type(text);
    row_ = keep;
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
