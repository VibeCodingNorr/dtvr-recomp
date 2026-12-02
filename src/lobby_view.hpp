// SPDX-License-Identifier: GPL-3.0-only
// The network lobby window (recomp, stage B3): src/lobby_screen.hpp drawn in the game's
// style — the wooden window border of the installation's sprites, the game font, PLAYER's
// rows of eight drivers and SBBUTTON's red focus frame — over the darkened screen. It owns
// the lobby's network side (host or client) until the game takes it over.
#pragma once

#include "layout.hpp"
#include "lobby_screen.hpp"
#include "text.hpp"
#include "window_border.hpp"

#include <SDL.h>

#include <memory>
#include <string>

namespace dtvr {

class LobbyView {
public:
    LobbyView(SDL_Renderer* renderer, const ScreenLayout& layout, TextRenderer& text)
        : renderer_(renderer), layout_(layout), text_(text) {}
    void setSprites(SpriteLookup sprites) { sprites_ = std::move(sprites); }

    bool isOpen() const { return screen_.isOpen(); }
    LobbyScreen& screen() { return screen_; }
    const LobbyScreen& screen() const { return screen_; }
    bool openHost(uint16_t port, const HelloMessage& mine, const Board& board, const std::vector<Town>& towns,
                  const std::array<std::string, kPlayerSlots>& names, bool english, std::string& error,
                  bool window = true, // window false: PLAYER is the lobby (recomp), no lobby window
                  uint16_t discoveryPort = kDiscoveryPort);
    void openJoin(bool english); // the name row starts with the last name (or the driver's)
    bool connect(const std::string& address, uint16_t port, const HelloMessage& mine, const Board& board,
                 const std::vector<Town>& towns, std::string& error,
                 bool window = true); // window false: PLAYER shows the client (recomp)
    const std::string& lastAddress() const { return lastAddress_; }
    void setLastAddress(const std::string& address) { lastAddress_ = address; }
    void close(); // ends the lobby and its connections

    void update(uint32_t nowMs);
    // Keys (also the pad's), text and the mouse (canvas coordinates).
    LobbyScreen::Result handle(const SDL_Event& event, uint32_t nowMs);
    void draw();

    LobbyHost* host() { return host_.get(); }
    LobbyClient* client() { return client_.get(); }
    std::unique_ptr<LobbyHost> releaseHost() { return std::move(host_); }
    std::unique_ptr<LobbyClient> releaseClient() { return std::move(client_); }

private:
    struct Geometry { SDL_Rect panel, title; std::vector<SDL_Rect> rows; SDL_Rect status; };
    Geometry geometry(size_t rows) const;
    int px(double v) const;

    SDL_Renderer* renderer_;
    const ScreenLayout& layout_;
    TextRenderer& text_;
    SpriteLookup sprites_;
    LobbyScreen screen_;
    std::unique_ptr<LobbyHost> host_;
    std::unique_ptr<LobbyClient> client_;
    std::string lastAddress_;
};

} // namespace dtvr
