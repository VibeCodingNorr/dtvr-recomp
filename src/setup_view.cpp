// SPDX-License-Identifier: GPL-3.0-only
#include "setup_view.hpp"

#include "osk.hpp"

namespace fs = std::filesystem;

namespace dtvr {
namespace {

constexpr char kLetters[kPlayerSlots] = {'d', 'f', 'e', 'm', 'u', 'j', 'i', 'v'}; // seg2:2D43

bool inside(const ScreenRect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
SDL_Rect rect(const ScreenRect& r) { return SDL_Rect{r.x, r.y, r.w, r.h}; }
constexpr int kStar = 100, kStop = 101, kName = 200; // kName + slot: the SBINPUT fields
// The recomp strip's entries (no ids of rally.exe; SBBUTTON siblings below the original ones).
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
    sound_ = -1;
}

// Recomp: PLAYER as the joiner's window after the join dialog connected (src/join_view.hpp):
// everything read-only, the star stays disabled (the host starts), Stop leaves.
void SetupView::setClientView(const PlayerClientView& view) {
    client_ = view;
    client_.active = true;
    buttons_.setEnabled(kStar, false);
    // The joiner cannot start (the host does): the star is not shown and never has the focus.
    if (buttons_.focus() == kStar) buttons_.setFocus(kStop);
}

void SetupView::setHostView(const PlayerHostView& view) {
    host_ = view;
    host_.active = true;
    buttons_.setEnabled(kStar, host_.canStart);
}

void SetupView::leaveHost() {
    if (!host_.active) return;
    for (int p = 0; p < kPlayerSlots; ++p) // a network driver has no player here
        status_[size_t(p)] = host_.network[size_t(p)] ? 0 : host_.pictures[size_t(p)];
    host_ = PlayerHostView{};
    buttons_.setEnabled(kStar, anyPlayer());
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

void SetupView::setName(int slot, const std::string& name) {
    if (slot < 0 || slot >= kPlayerSlots || fieldReadOnly(slot)) return;
    std::string& field = names_[size_t(slot)];
    field.clear();
    appendNameText(field, name, kNameFieldLimit); // the field's own rules (seg1:1F27 / 1F35)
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

// Recomp: the strip between stop and star, three rows ending with the star's bottom: the
// extra switch, then (host / client mode) two lines of static information.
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

SetupView::Result SetupView::press(int id) {
    if (id == kStar) return Result::Start;
    if (id == kStop) return Result::Cancel;
    if (id >= 0 && id < kPlayerSlots) {
        if (client_.active) { // recomp: the joiner asks for a driver that is off or a computer's
            if (!client_.selectable[size_t(id)]) {
                sound_ = 7; // as a disabled SBBUTTON's press (seg1:1357)
                return Result::None;
            }
            resultSlot_ = id;
            return Result::SeatRequest;
        }
        if (host_.active) { // recomp: the host's slots, cycled by the game window
            resultSlot_ = id;
            return Result::HostDriver;
        }
        uint8_t& s = status_[size_t(id)]; // seg1:0A79: 0 -> 1 -> 2 -> 0
        s = uint8_t(s >= 2 ? 0 : s + 1);
        buttons_.setEnabled(kStar, anyPlayer());
        return Result::None;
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
    const bool startable = client_.active ? false : host_.active ? host_.canStart : anyPlayer(); // the joiner: the host starts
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
        if (!readOnly) appendNameText(names_[size_t(editing_)], event.text.text, kNameFieldLimit); // seg1:1F00
        return Result::None;
    } else if (event.type == SDL_KEYDOWN) {
        const SDL_Keycode key = event.key.keysym.sym;
        if (editing_ >= 0 && key == SDLK_BACKSPACE) { // seg1:1FB3: sound 8, or 7 when empty
            if (readOnly) { sound_ = 7; return Result::None; } // recomp: a network player's name
            sound_ = eraseNameChar(names_[size_t(editing_)]);
            return Result::None;
        }
        if (editing_ >= 0) { // SBINPUT (seg1:21E5): other keys, Escape too, do nothing
            in = buttons_.fieldKey(key, event.key.keysym.mod);
            sound_ = in.sound;
            if (in.moved) followFocus();
            // Posted on to PLAYER (seg1:2190), which starts (seg1:0C3B). RECOMP, the network
            // lobby (user decision 2026-12-02): there Return only ends the editing (SBINPUT has
            // moved the focus, seg1:2144); the game starts by the star alone.
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER)
                return player_lobby::returnStarts(host_.active, true, false, startable) ? Result::Start : Result::None;
            return Result::None;
        }
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { // seg1:0C3B
            // RECOMP, the network lobby: Return starts only with the star focused.
            return player_lobby::returnStarts(host_.active, false, buttons_.focus() == kStar, startable) ? Result::Start
                                                                                                    : Result::None;
        }
        if (key == SDLK_ESCAPE) return Result::Cancel;
        // PLAYER's own WM_KEYDOWN (seg1:0C35 -> 0C7A), reached from a focused SBBUTTON (F1-F9
        // posted on, seg1:1096; F10 as WM_SYSKEYDOWN, seg1:0F4B), never from a name field
        // (SBINPUT keeps them, seg1:21E5). F1-F8 send WM_COMMAND 0x1392 + n (seg1:0C5B), the
        // driver's own command (seg1:0A6E) without the button's press: no Plopp02, no focus.
        // F10 sends 0x139A, the star's command, when a slot is in play (seg1:0C3B, seg2:0368),
        // also with the star disabled. F9 and every other key: nothing (seg1:0C74).
        // RECOMP (network lobby): the same as a click on that driver / the star; a held key
        // repeats only in the single player PLAYER, where Windows repeats WM_KEYDOWN.
        if (key >= SDLK_F1 && key <= SDLK_F8) {
            if (event.key.repeat && (host_.active || client_.active)) return Result::None;
            return press(int(key - SDLK_F1));
        }
        if (key == SDLK_F10) {
            if (event.key.repeat && (host_.active || client_.active)) return Result::None;
            return startable ? Result::Start : Result::None;
        }
        in = buttons_.key(key, event.key.keysym.mod, false);
        if (in.moved) followFocus();
        if (client_.active && buttons_.focus() == kStar) buttons_.setFocus(kStop); // not shown to him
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

void SetupView::draw() {
    if (!open_) return;
    if (SDL_Texture* back = bitmap("menu.bmp")) {
        SDL_RenderCopy(renderer_, back, nullptr, nullptr);
        if (client_.active) { // recomp: menu.bmp carries the star's picture too; paper over it
            const SDL_Rect star = rect(geometry_.start);
            const SDL_Rect dst{star.x - 8, star.y - 8, star.w + 16, star.h + 16};
            const SDL_Rect src{dst.x - dst.w - 10, dst.y, dst.w, dst.h}; // the paper beside it
            SDL_RenderCopy(renderer_, back, &src, &dst);
        }
    }
    for (const SbButton& b : buttons_.buttons()) {
        if (b.field) continue; // the names are drawn below
        if (b.id == kStar && client_.active) continue; // recomp: the joiner cannot start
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
    if (!(client_.active && buttons_.focus() == kStar)) buttons_.drawFocus(renderer_);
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
    // Recomp: PLAYER as the host's lobby (src/player_lobby.hpp): its line and the joiners
    // without a driver (a waiting joiner is asked in the message window).
    TextStyle small = label;
    small.pixelHeight = std::max(11, extra.h * 3 / 5);
    const SDL_Rect line = stripRow(1), last = stripRow(2);
    SDL_RenderSetClipRect(renderer_, &line);
    text_.draw(renderer_, host_.status, ScreenRect{line.x, line.y + 2, line.w, line.h}, small);
    SDL_RenderSetClipRect(renderer_, &last);
    text_.draw(renderer_, host_.info, ScreenRect{last.x, last.y + 2, last.w, last.h}, small);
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
    line(1, client_.status);
    line(2, client_.info);
}

} // namespace dtvr
