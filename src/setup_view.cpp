// SPDX-License-Identifier: GPL-3.0-only
#include "setup_view.hpp"

#include "lobby_screen.hpp"
#include "osk.hpp"

namespace fs = std::filesystem;

namespace dtvr {
namespace {

constexpr char kLetters[kPlayerSlots] = {'d', 'f', 'e', 'm', 'u', 'j', 'i', 'v'}; // seg2:2D43

bool inside(const ScreenRect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
SDL_Rect rect(const ScreenRect& r) { return SDL_Rect{r.x, r.y, r.w, r.h}; }
constexpr int kStar = 100, kStop = 101, kName = 200; // kName + slot: the SBINPUT fields
// The recomp strip's entries (no ids of rally.exe; SBBUTTON siblings below the original ones).
constexpr int kStripFirst = 300, kAccept = 303, kRefuse = 304;
constexpr SDL_Color kInk{67, 27, 0, 255}; // the dialogs' text colour 0x45, as the extra switch

} // namespace

SetupView::SetupView(SDL_Renderer* renderer, const fs::path& root, const ScreenLayout& layout, TextRenderer& text)
    : renderer_(renderer), root_(root), layout_(layout), text_(text), geometry_(setupGeometry(layout.baseWidth, layout.edition)) {}

void SetupView::open(const std::array<uint8_t, kPlayerSlots>& status, const std::array<std::string, kPlayerSlots>& names) {
    status_ = status;
    names_ = names;
    editing_ = -1;
    open_ = true;
    // In creation order, the z-order the arrow keys walk (seg1:2474 ff.): star (seg1:05C9),
    // stop (0687), then for the slots 7 down to 0 the name field SBINPUT (071E, id 0x139C
    // + slot) and the driver button (0830, id 0x1392 + slot).
    std::vector<SbButton> buttons;
    buttons.push_back({kStar, rect(geometry_.start), anyPlayer()}); // disabled without players
    buttons.push_back({kStop, rect(geometry_.stop), true});
    for (int p = kPlayerSlots - 1; p >= 0; --p) {
        buttons.push_back({kName + p, rect(geometry_.name[size_t(p)]), true, true});
        buttons.push_back({p, rect(geometry_.driver[size_t(p)]), true});
    }
    buttons_.reset(std::move(buttons), kStar); // seg1:0409: SetFocus(DS:A6E8) = the star (index 8, seg1:083B)
    host_ = PlayerHostView{};
    client_ = PlayerClientView{};
    strip_.clear();
    rebuildStrip();
    sound_ = -1;
}

bool SetupView::originalId(int id) const {
    return (id >= 0 && id < kPlayerSlots) || id == kStar || id == kStop || (id >= kName && id < kName + kPlayerSlots);
}

std::string& SetupView::fieldRef(int field) {
    if (field == kAddressField) return address_;
    if (field == kOwnNameField) return ownName_;
    return names_[size_t(field)];
}

const std::string& SetupView::fieldText(int field) const {
    if (field == kAddressField) return address_;
    if (field == kOwnNameField) return ownName_;
    return names_[size_t(field)];
}

size_t SetupView::fieldLimit(int field) const {
    if (field == kAddressField) return 64;
    if (field == kOwnNameField) return kPlayerNameMax;
    return kNameFieldLimit; // the field's 19 (seg1:1D28)
}

void SetupView::openClient(const std::string& address, const std::string& name) {
    address_.clear();
    LobbyScreen::appendAddress(address_, address);
    ownName_ = utf8Prefix(name, kPlayerNameMax);
    setClientView(PlayerClientView{}); // marks itself active; the game window fills it next
    buttons_.setFocus(kName + kAddressField); // the address first
    followFocus();
}

void SetupView::setClientView(const PlayerClientView& view) {
    client_ = view;
    client_.active = true;
    buttons_.setEnabled(kStar, client_.canConnect);
    rebuildStrip();
}

// Outside host mode the strip has no entry in the walk (the extra switch is a click or F9 as
// before), so PLAYER's walk is rally.exe's; in host mode the joiner's answers join it.
std::vector<int> SetupView::stripEntries() const {
    if (host_.active && host_.waitingPeer > 0) return {kAccept, kRefuse};
    if (client_.active && !client_.connected) return {kName + kAddressField, kName + kOwnNameField};
    return {};
}

// Recomp: the strip's entries follow the original buttons (the bottom of the z-order); the
// focus stays where it is unless its entry went away (then the star, as at the start).
void SetupView::rebuildStrip() {
    const std::vector<int> wanted = stripEntries();
    if (wanted == strip_) return;
    std::vector<SbButton> buttons;
    for (const SbButton& b : buttons_.buttons())
        if (originalId(b.id)) buttons.push_back(b);
    for (int id : wanted) buttons.push_back({id, entryRect(id), true, id >= kName && id < kStripFirst});
    int focus = buttons_.focus();
    bool kept = false;
    for (const SbButton& b : buttons) kept = kept || b.id == focus;
    buttons_.reset(std::move(buttons), kept ? focus : kStar);
    strip_ = wanted;
    followFocus();
}

void SetupView::setHostView(const PlayerHostView& view) {
    host_ = view;
    host_.active = true;
    buttons_.setEnabled(kStar, host_.canStart);
    rebuildStrip();
}

void SetupView::leaveHost() {
    if (!host_.active) return;
    for (int p = 0; p < kPlayerSlots; ++p) // a network driver has no player here
        status_[size_t(p)] = host_.network[size_t(p)] ? 0 : host_.pictures[size_t(p)];
    host_ = PlayerHostView{};
    buttons_.setEnabled(kStar, anyPlayer());
    rebuildStrip();
}

uint8_t SetupView::picture(int slot) const {
    if (client_.active) return client_.pictures[size_t(slot)];
    return host_.active ? host_.pictures[size_t(slot)] : status_[size_t(slot)];
}

void SetupView::stopEditing() {
    if (editing_ >= 0) SDL_StopTextInput();
    editing_ = -1;
}

void SetupView::followFocus() { // a name field gets the keyboard focus through the walk
    if (!open_ || !buttons_.fieldFocused()) { stopEditing(); return; }
    if (editing_ < 0) SDL_StartTextInput();
    editing_ = buttons_.focus() - kName;
}

void SetupView::close() {
    if (editing_ >= 0) SDL_StopTextInput();
    editing_ = -1;
    open_ = false;
    host_ = PlayerHostView{};
    client_ = PlayerClientView{};
}

void SetupView::setName(int field, const std::string& name) {
    if (field < 0 || field > kOwnNameField || fieldReadOnly(field)) return;
    std::string& text = fieldRef(field);
    text.clear();
    if (field == kAddressField) LobbyScreen::appendAddress(text, name);
    else appendNameText(text, name, field == kOwnNameField ? kPlayerNameMax : kNameFieldLimit); // seg1:1F27 / 1F35
}

std::array<std::string, kPlayerSlots> SetupView::names() const {
    std::array<std::string, kPlayerSlots> out;
    for (size_t p = 0; p < out.size(); ++p) out[p] = utf8Prefix(names_[p], kPlayerNameMax); // seg1:0BB7
    return out;
}

bool SetupView::anyPlayer() const { // seg2:0368: number of slots in play
    for (uint8_t s : status_) if (s) return true;
    return false;
}

SDL_Texture* SetupView::bitmap(const std::string& file) {
    auto it = cache_.find(file);
    if (it == cache_.end()) {
        Texture t(nullptr, SDL_DestroyTexture);
        const fs::path path =
            findCaseInsensitive(root_, fs::path("butt") / std::to_string(layout_.artDir) / "pl_menu" / file);
        if (!path.empty()) {
            auto surface = loadBmp(path);
            t.reset(SDL_CreateTextureFromSurface(renderer_, surface.get()));
        }
        it = cache_.emplace(file, std::move(t)).first;
    }
    return it->second.get();
}

// Recomp: the strip between stop and star, three rows ending with the star's bottom:
// the extra switch, the network entries (host mode: the lobby's line), the waiting joiner.
SDL_Rect SetupView::stripRow(int row) const {
    const SDL_Rect stop = rect(geometry_.stop), star = rect(geometry_.start);
    const int x = stop.x + stop.w + 24, h = std::max(20, star.h / 3);
    return SDL_Rect{x, star.y + star.h - 3 * h + row * h, star.x - 24 - x, h};
}

// Outside host mode the switch keeps its place, centred on the star (round 106).
SDL_Rect SetupView::extraRect() const {
    if (host_.active) return stripRow(0);
    const SDL_Rect row = stripRow(0), star = rect(geometry_.start);
    return SDL_Rect{row.x, star.y + (star.h - row.h) / 2, row.w, row.h};
}

SDL_Rect SetupView::entryRect(int id) const {
    if (id == kName + kAddressField || id == kName + kOwnNameField) { // after a label of 30 %
        const SDL_Rect row = stripRow(id == kName + kAddressField ? 1 : 2);
        const int label = row.w * 3 / 10;
        return SDL_Rect{row.x + label, row.y, row.w - label, row.h};
    }
    const SDL_Rect row = stripRow(2);
    const int gap = 8, fifth = row.w / 5;
    switch (id) {
    case kAccept: return SDL_Rect{row.x + row.w - 2 * fifth - gap, row.y + 2, fifth, row.h - 4};
    case kRefuse: return SDL_Rect{row.x + row.w - fifth, row.y + 2, fifth, row.h - 4};
    default: return row;
    }
}

SetupView::Result SetupView::press(int id) {
    if (id == kStar) return Result::Start;
    if (id == kStop) return Result::Cancel;
    if (id >= 0 && id < kPlayerSlots) {
        if (client_.active) return Result::None; // recomp: the host assigns the drivers
        if (host_.active) { // recomp: the host's slots, cycled by the game window
            resultSlot_ = id;
            return Result::HostDriver;
        }
        uint8_t& s = status_[size_t(id)]; // seg1:0A79: 0 -> 1 -> 2 -> 0
        s = uint8_t(s >= 2 ? 0 : s + 1);
        buttons_.setEnabled(kStar, anyPlayer());
        return Result::None;
    }
    if (id == kAccept || id == kRefuse) { // the recomp strip in host mode
        resultPeer_ = host_.waitingPeer;
        return id == kAccept ? Result::Accept : Result::Refuse;
    }
    return Result::None;
}

SetupView::Result SetupView::handle(const SDL_Event& event) {
    if (!open_) return Result::None;
    // The recomp extension's switch (no counterpart in rally.exe).
    const SDL_Rect extra = extraRect();
    bool toggle = event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F9 && editing_ < 0;
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const SDL_Point at{event.button.x, event.button.y};
        toggle = SDL_PointInRect(&at, &extra);
    }
    if (client_.active) toggle = false; // the joiner has no say in the host's rules
    if (toggle) {
        extraCards_ = !extraCards_;
        sound_ = 2; // Plopp02 like a switch
        return Result::None;
    }
    const bool startable = client_.active ? client_.canConnect : host_.active ? host_.canStart : anyPlayer();
    const bool readOnly = fieldReadOnly(editing_);
    SbButtonGroup::Input in;
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const int x = event.button.x, y = event.button.y;
        for (int p = 0; p < kPlayerSlots; ++p)
            if (inside(geometry_.name[size_t(p)], x, y)) { // the SBINPUT field takes the focus
                buttons_.setFocus(kName + p);
                followFocus();
                return Result::None;
            }
        for (const int id : strip_) { // recomp: the client mode's fields
            const SDL_Rect r = entryRect(id);
            const SDL_Point at{x, y};
            if (id < kStripFirst && SDL_PointInRect(&at, &r)) {
                buttons_.setFocus(id);
                followFocus();
                return Result::None;
            }
        }
        // The star is disabled with EnableWindow (seg1:0853): its clicks go to PLAYER,
        // which has no WM_LBUTTONDOWN handler (dispatch seg1:0CC8), so nothing happens.
        const SDL_Rect star = rect(geometry_.start);
        const SDL_Point at{x, y};
        if (!startable && SDL_PointInRect(&at, &star)) return Result::None;
        in = buttons_.mouseDown(x, y); // a button takes the focus; elsewhere it stays
        followFocus();
    } else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
        in = buttons_.mouseUp(event.button.x, event.button.y);
    } else if (event.type == SDL_TEXTINPUT && editing_ >= 0) {
        if (editing_ == kAddressField) LobbyScreen::appendAddress(address_, event.text.text); // recomp
        else if (editing_ == kOwnNameField) appendNameText(ownName_, event.text.text, kPlayerNameMax); // recomp
        else if (!readOnly) appendNameText(names_[size_t(editing_)], event.text.text, kNameFieldLimit); // seg1:1F00
        return Result::None;
    } else if (event.type == SDL_KEYDOWN) {
        const SDL_Keycode key = event.key.keysym.sym;
        if (editing_ >= 0 && key == SDLK_BACKSPACE) { // seg1:1FB3: sound 8, or 7 when empty
            if (readOnly) { sound_ = 7; return Result::None; } // recomp: a network player's name
            sound_ = eraseNameChar(fieldRef(editing_));
            return Result::None;
        }
        if (editing_ >= 0) { // SBINPUT (seg1:21E5): other keys, Escape too, do nothing
            in = buttons_.fieldKey(key, event.key.keysym.mod);
            sound_ = in.sound;
            if (in.moved) followFocus();
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) // posted on to PLAYER (seg1:2190)
                return startable ? Result::Start : Result::None; // seg1:0C3B
            return Result::None;
        }
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) return startable ? Result::Start : Result::None; // seg1:0C3B
        if (key == SDLK_ESCAPE) return Result::Cancel;
        in = buttons_.key(key, event.key.keysym.mod, false);
        if (in.moved) followFocus();
    }
    sound_ = in.sound;
    if (in.cancel) return Result::Cancel;
    return in.id >= 0 ? press(in.id) : Result::None;
}

// Recomp: our own network symbol (SDL primitives, no original art) in the lower right
// corner of a network player's driver button: three nodes joined by two lines.
void SetupView::drawNetworkMarker(const SDL_Rect& driver) {
    const int size = std::max(14, driver.w / 4), pad = std::max(2, driver.w / 30);
    const SDL_Rect badge{driver.x + driver.w - size - pad, driver.y + driver.h - size - pad, size, size};
    SDL_SetRenderDrawColor(renderer_, 226, 206, 160, 255);
    SDL_RenderFillRect(renderer_, &badge);
    SDL_SetRenderDrawColor(renderer_, kInk.r, kInk.g, kInk.b, 255);
    SDL_RenderDrawRect(renderer_, &badge);
    const int n = std::max(4, size / 4); // a node's side
    const SDL_Point top{badge.x + size / 2, badge.y + size / 4 + 1};
    const SDL_Point left{badge.x + size / 4, badge.y + size * 3 / 4 - 1};
    const SDL_Point right{badge.x + size * 3 / 4, badge.y + size * 3 / 4 - 1};
    SDL_SetRenderDrawColor(renderer_, 20, 60, 140, 255);
    for (int d = -1; d <= 1; ++d) {
        SDL_RenderDrawLine(renderer_, top.x + d, top.y, left.x + d, left.y);
        SDL_RenderDrawLine(renderer_, top.x + d, top.y, right.x + d, right.y);
    }
    for (const SDL_Point& p : {top, left, right}) {
        const SDL_Rect node{p.x - n / 2, p.y - n / 2, n, n};
        SDL_RenderFillRect(renderer_, &node);
    }
}

// Recomp: a text entry of the strip (a thin box in the dialogs' ink, the label centred).
void SetupView::drawEntry(int id, const std::string& label) {
    const SDL_Rect r = entryRect(id);
    SDL_SetRenderDrawColor(renderer_, kInk.r, kInk.g, kInk.b, 255);
    SDL_RenderDrawRect(renderer_, &r);
    const TextStyle style{std::max(11, r.h * 2 / 3), true, false, true, false, 0, kInk};
    SDL_RenderSetClipRect(renderer_, &r);
    text_.draw(renderer_, label, ScreenRect{r.x, r.y + (r.h - style.pixelHeight) / 2 - 1, r.w, r.h}, style);
    SDL_RenderSetClipRect(renderer_, nullptr);
    if (buttons_.focus() == id) { // SBBUTTON's red focus, thinner on the small entries
        SDL_SetRenderDrawColor(renderer_, 255, 0, 0, 255);
        for (int k = 0; k < 2; ++k) {
            const SDL_Rect f{r.x + k, r.y + k, r.w - 2 * k, r.h - 2 * k};
            SDL_RenderDrawRect(renderer_, &f);
        }
    }
}

void SetupView::draw() {
    if (!open_) return;
    if (SDL_Texture* back = bitmap("menu.bmp")) SDL_RenderCopy(renderer_, back, nullptr, nullptr);
    for (const SbButton& b : buttons_.buttons()) {
        if (b.field || b.id >= kStripFirst) continue; // the names and the strip are drawn below
        const std::string file = b.id == kStar ? "star.bmp" : b.id == kStop ? "stop.bmp"
                               : std::string(1, kLetters[b.id]) + std::to_string(picture(b.id)) + ".bmp";
        if (SDL_Texture* t = bitmap(file)) {
            const SDL_Rect pic = buttons_.pictureRect(b);
            SDL_RenderSetClipRect(renderer_, &b.rect);
            SDL_RenderCopy(renderer_, t, nullptr, &pic);
            SDL_RenderSetClipRect(renderer_, nullptr);
        }
        if (b.id < kPlayerSlots && ((host_.active && host_.network[size_t(b.id)])
                                    || (client_.active && client_.network[size_t(b.id)])))
            drawNetworkMarker(b.rect);
    }
    if (buttons_.focus() < kStripFirst) buttons_.drawFocus(renderer_);
    for (int p = 0; p < kPlayerSlots; ++p) {
        // SBINPUT (seg1:1DC8, round 109): TextOut at (0, 0) of the field in Times New
        // Roman italic weight 600 at 20 / 17 / 15 (seg1:1C85 by seg6:12FA), no text
        // colour (black), transparent; the caret after the text.
        static constexpr int kInput[3] = {0x14, 0x11, 0xF};
        const int res = layout_.resolution();
        const ScreenRect& r = geometry_.name[size_t(p)];
        const bool remote = fieldReadOnly(p); // recomp: the lobby's names, no caret
        const std::string shown = client_.active ? client_.names[size_t(p)]
                                : remote         ? host_.remote[size_t(p)]
                                                 : names_[size_t(p)] + (p == editing_ ? "|" : "");
        TextStyle style{kInput[res], true, true, false, false, 0, SDL_Color{0, 0, 0, 255}};
        style.serif = true;
        text_.draw(renderer_, shown, ScreenRect{r.x, r.y, r.w, r.h}, style);
    }
    if (client_.active) { drawClient(); return; }
    // Recomp extension: a box and its label in the text colour of the dialogs (0x45).
    const SDL_Rect extra = extraRect();
    const int side = extra.h * 3 / 4;
    const SDL_Rect box{extra.x, extra.y + (extra.h - side) / 2, side, side};
    SDL_SetRenderDrawColor(renderer_, kInk.r, kInk.g, kInk.b, 255);
    SDL_RenderDrawRect(renderer_, &box);
    if (extraCards_) {
        const SDL_Rect fill{box.x + 3, box.y + 3, box.w - 6, box.h - 6};
        SDL_RenderFillRect(renderer_, &fill);
    }
    const TextStyle label{std::max(12, extra.h * 2 / 3), true, false, false, false, 0, kInk};
    text_.draw(renderer_, "Computer spielen alle Karten (Ergänzung, F9)",
               ScreenRect{box.x + side + 8, extra.y, extra.w - side - 8, extra.h}, label);
    if (!host_.active) return;
    // Recomp: PLAYER as the host's lobby (src/player_lobby.hpp): its line and the joiner.
    TextStyle small = label;
    small.pixelHeight = std::max(11, extra.h * 3 / 5);
    const SDL_Rect line = stripRow(1), last = stripRow(2);
    SDL_RenderSetClipRect(renderer_, &line);
    text_.draw(renderer_, host_.status, ScreenRect{line.x, line.y + 2, line.w, line.h}, small);
    SDL_RenderSetClipRect(renderer_, &last);
    if (host_.waitingPeer > 0) {
        const SDL_Rect accept = entryRect(kAccept);
        const SDL_Rect left{last.x, last.y, accept.x - 8 - last.x, last.h};
        SDL_RenderSetClipRect(renderer_, &left);
        text_.draw(renderer_, host_.waiting, ScreenRect{left.x, left.y + 2, left.w, left.h}, small);
        SDL_RenderSetClipRect(renderer_, nullptr);
        drawEntry(kAccept, host_.accept);
        drawEntry(kRefuse, host_.refuse);
    } else {
        text_.draw(renderer_, host_.info, ScreenRect{last.x, last.y + 2, last.w, last.h}, small);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
}

// Recomp: a client mode field, an SBINPUT look (Times italic, black, the caret while it has
// the focus) over a thin line in the dialogs' ink, its label before it.
void SetupView::drawClientField(int field, const std::string& label) {
    const SDL_Rect r = entryRect(kName + field);
    const SDL_Rect row = stripRow(field == kAddressField ? 1 : 2);
    TextStyle small{std::max(11, row.h * 3 / 5), true, false, false, false, 0, kInk};
    text_.draw(renderer_, label, ScreenRect{row.x, row.y + 3, r.x - row.x - 6, row.h}, small);
    SDL_SetRenderDrawColor(renderer_, kInk.r, kInk.g, kInk.b, 255);
    SDL_RenderDrawLine(renderer_, r.x, r.y + r.h - 2, r.x + r.w - 1, r.y + r.h - 2);
    static constexpr int kInput[3] = {0x14, 0x11, 0xF}; // SBINPUT's heights (seg1:1C85)
    TextStyle style{std::min(kInput[layout_.resolution()], r.h - 2), true, true, false, false, 0, SDL_Color{0, 0, 0, 255}};
    style.serif = true;
    SDL_RenderSetClipRect(renderer_, &r);
    text_.draw(renderer_, fieldText(field) + (editing_ == field ? "|" : ""), ScreenRect{r.x + 2, r.y, r.w - 2, r.h}, style);
    SDL_RenderSetClipRect(renderer_, nullptr);
}

// Recomp: the strip in client mode (no extra switch: the host's rules).
void SetupView::drawClient() {
    const SDL_Rect top = stripRow(0);
    TextStyle small{std::max(11, top.h * 3 / 5), true, false, false, false, 0, kInk};
    const auto line = [&](int row, const std::string& text) {
        const SDL_Rect r = stripRow(row);
        SDL_RenderSetClipRect(renderer_, &r);
        text_.draw(renderer_, text, ScreenRect{r.x, r.y + 3, r.w, r.h}, small);
        SDL_RenderSetClipRect(renderer_, nullptr);
    };
    if (client_.connected) {
        line(1, client_.status);
        line(2, client_.info);
        return;
    }
    line(0, client_.info.empty() ? client_.status : client_.info);
    drawClientField(kAddressField, client_.addressLabel);
    drawClientField(kOwnNameField, client_.nameLabel);
}

} // namespace dtvr
