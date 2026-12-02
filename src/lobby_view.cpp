// SPDX-License-Identifier: GPL-3.0-only
#include "lobby_view.hpp"

#include <algorithm>
#include <iostream>
#include <cmath>

namespace dtvr {

namespace {

constexpr SDL_Color kPaper{226, 206, 160, 255}; // the message window's paper tone
constexpr SDL_Color kInk{40, 24, 10, 255};
constexpr SDL_Color kMuted{120, 96, 64, 255};
constexpr SDL_Color kFocus{255, 0, 0, 255};     // SBBUTTON's focus frame (seg1:19B6)

void fill(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}

bool inside(const SDL_Rect& r, int x, int y) {
    const SDL_Point p{x, y};
    return SDL_PointInRect(&p, &r) == SDL_TRUE;
}

} // namespace

int LobbyView::px(double v) const { return int(std::lround(v * layout_.height / 768.0)); }

bool LobbyView::openHost(uint16_t port, const HelloMessage& mine, const Board& board, const std::vector<Town>& towns,
                         const std::array<std::string, kPlayerSlots>& names, bool english, std::string& error,
                         bool window, uint16_t discoveryPort) {
    close();
    host_ = LobbyHost::open(port, mine, board, towns, names, error);
    if (!host_) return false;
    host_->setEnglish(english);
    screen_.setEnglish(english);
    // Recomp: LAN discovery (src/lan_discovery.hpp); without it the address is typed.
    if (std::string udp; !host_->startDiscovery(discoveryPort, DTVR_VERSION, udp))
        std::cerr << "Netzwerkspiel: keine LAN-Suche: " << udp << "\n";
    if (!window) { // PLAYER shows the lobby; the notes of an earlier lobby are gone
        screen_.clearNotes();
        return true;
    }
    screen_.openHost();
    if (screen_.name().empty()) screen_.setName(names[0]);
    host_->setHostName(screen_.name());
    SDL_StartTextInput();
    return true;
}

void LobbyView::openJoin(bool english) {
    close();
    screen_.setEnglish(english);
    screen_.openJoin(lastAddress_);
    SDL_StartTextInput();
}

bool LobbyView::connect(const std::string& address, uint16_t port, const HelloMessage& mine, const Board& board,
                        const std::vector<Town>& towns, std::string& error, bool window) {
    client_ = LobbyClient::join(address, port, mine, board, towns, error);
    if (!client_) return false;
    if (!window) return true;
    lastAddress_ = screen_.address();
    screen_.showClient();
    return true;
}

void LobbyView::close() {
    screen_.close();
    host_.reset();
    client_.reset();
}

void LobbyView::update(uint32_t nowMs) {
    if (host_) {
        host_->update(nowMs);
        for (const std::string& n : host_->takeNotes()) screen_.note(n);
    }
    if (client_) client_->update();
}

LobbyScreen::Result LobbyView::handle(const SDL_Event& event, uint32_t nowMs) {
    using In = LobbyScreen::Input;
    if (event.type == SDL_TEXTINPUT) return screen_.type(event.text.text, host_.get(), client_.get());
    if (event.type == SDL_KEYDOWN) {
        switch (event.key.keysym.sym) {
        case SDLK_UP: return screen_.input(In::Up, host_.get(), client_.get(), nowMs);
        case SDLK_DOWN: case SDLK_TAB: return screen_.input(In::Down, host_.get(), client_.get(), nowMs);
        case SDLK_LEFT: return screen_.input(In::Left, host_.get(), client_.get(), nowMs);
        case SDLK_RIGHT: return screen_.input(In::Right, host_.get(), client_.get(), nowMs);
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
            return screen_.input(In::Accept, host_.get(), client_.get(), nowMs);
        case SDLK_BACKSPACE: return screen_.input(In::Erase, host_.get(), client_.get(), nowMs);
        case SDLK_ESCAPE: return screen_.input(In::Back, host_.get(), client_.get(), nowMs);
        default: return {};
        }
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const auto rows = screen_.rows(host_.get(), client_.get());
        const Geometry g = geometry(rows.size());
        for (size_t i = 0; i < g.rows.size(); ++i)
            if (inside(g.rows[i], event.button.x, event.button.y)) {
                screen_.setFocus(int(i));
                // A click on a slot's right half chooses the next player, on its left half the previous.
                if (rows[i].kind == LobbyScreen::Row::Kind::Slot)
                    return screen_.input(event.button.x > g.rows[i].x + g.rows[i].w / 2 ? In::Right : In::Left,
                                         host_.get(), client_.get(), nowMs);
                return screen_.input(In::Accept, host_.get(), client_.get(), nowMs);
            }
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT)
        return screen_.input(In::Back, host_.get(), client_.get(), nowMs);
    return {};
}

LobbyView::Geometry LobbyView::geometry(size_t rows) const {
    Geometry g;
    const int rowH = px(30), w = std::min(layout_.width - px(40), px(760));
    const int h = px(70) + int(rows) * rowH + px(110);
    g.panel = {(layout_.width - w) / 2, std::max(0, (layout_.height - h) / 2), w, h};
    g.title = {g.panel.x + px(24), g.panel.y + px(22), w - px(48), px(34)};
    for (size_t i = 0; i < rows; ++i)
        g.rows.push_back({g.panel.x + px(24), g.title.y + g.title.h + px(10) + int(i) * rowH, w - px(48), rowH - px(4)});
    g.status = {g.panel.x + px(24), g.panel.y + h - px(96), w - px(48), px(80)};
    return g;
}

void LobbyView::draw() {
    if (!isOpen()) return;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 150);
    const SDL_Rect all{0, 0, layout_.width, layout_.height};
    SDL_RenderFillRect(renderer_, &all);
    const auto rows = screen_.rows(host_.get(), client_.get());
    const Geometry g = geometry(rows.size());
    fill(renderer_, g.panel, kPaper);
    if (sprites_) drawWindowBorder(renderer_, sprites_, g.panel, BorderSize::Thick);
    TextStyle title;
    title.pixelHeight = px(24);
    title.color = kInk;
    text_.draw(renderer_, screen_.title(), ScreenRect{g.title.x, g.title.y, g.title.w, g.title.h}, title);
    TextStyle label;
    label.pixelHeight = px(17);
    for (size_t i = 0; i < rows.size(); ++i) {
        const LobbyScreen::Row& row = rows[i];
        const SDL_Rect& r = g.rows[i];
        label.color = row.enabled ? kInk : kMuted;
        label.right = false;
        const bool wide = row.kind != LobbyScreen::Row::Kind::Slot && row.kind != LobbyScreen::Row::Kind::Address;
        text_.draw(renderer_, row.label, ScreenRect{r.x + px(10), r.y + px(4), wide ? r.w / 2 : px(160), r.h}, label);
        if (!row.value.empty()) {
            std::string value = row.value;
            if (row.kind == LobbyScreen::Row::Kind::Address && int(i) == screen_.focus()) value += "_"; // the caret
            text_.draw(renderer_, value, ScreenRect{r.x + (wide ? r.w / 2 : px(180)), r.y + px(4), r.w - (wide ? r.w / 2 : px(190)), r.h},
                       label);
        }
        if (int(i) == screen_.focus()) {
            SDL_SetRenderDrawColor(renderer_, kFocus.r, kFocus.g, kFocus.b, 255);
            for (int k = 0; k < 3; ++k) {
                const SDL_Rect f{r.x + k, r.y + k, r.w - 2 * k, r.h - 2 * k};
                SDL_RenderDrawRect(renderer_, &f);
            }
        }
    }
    TextStyle small;
    small.pixelHeight = px(14);
    small.bold = false;
    small.color = kInk;
    const int line = px(17);
    text_.drawWrapped(renderer_, screen_.status(host_.get(), client_.get()),
                      ScreenRect{g.status.x, g.status.y, g.status.w, 2 * line}, small);
    int y = g.status.y + 2 * line;
    for (const std::string& n : screen_.notes()) { // the latest messages (joiners, refusals, leavers)
        text_.draw(renderer_, n, ScreenRect{g.status.x, y, g.status.w, line}, small);
        y += line;
    }
}

} // namespace dtvr
