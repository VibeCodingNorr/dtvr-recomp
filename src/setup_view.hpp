// SPDX-License-Identifier: GPL-3.0-only
// The player setup window PLAYER of rally.exe (seg1:02BD, procedure seg1:0A60;
// round 36): butt/<n>/pl_menu/menu.bmp, one button per driver with the picture
// <letter><status>.bmp, a name field per driver and the buttons star (start) and
// stop. Geometry from the tables DS:1BD4 / DS:1CC4; evidence in docs/formats.md
// "Player setup".
#pragma once

#include "game.hpp"
#include "layout.hpp"
#include "player_lobby.hpp"
#include "sb_button.hpp"
#include "sdl_assets.hpp"
#include "text.hpp"

#include <SDL.h>

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dtvr {


class SetupView {
public:
    SetupView(SDL_Renderer* renderer, const std::filesystem::path& root, const ScreenLayout& layout,
              TextRenderer& text);
    void open(const std::array<uint8_t, kPlayerSlots>& status, const std::array<std::string, kPlayerSlots>& names);
    void close();
    bool isOpen() const { return open_; }
    const std::array<uint8_t, kPlayerSlots>& status() const { return status_; }
    // The names PLAYER hands to the game: GetWindowText(..., 0x13) (seg1:0BB7) of each
    // field keeps at most 18 of its characters (kPlayerNameMax, src/osk.hpp).
    std::array<std::string, kPlayerSlots> names() const;
    // A name field's own text: up to 19 characters (kNameFieldLimit, seg1:1D28), all shown.
    // Fields 0-7 are the drivers' names; in client mode (recomp) kAddressField and
    // kOwnNameField are the host's address and the joiner's own name.
    static constexpr int kAddressField = kPlayerSlots, kOwnNameField = kPlayerSlots + 1;
    const std::string& fieldText(int field) const;
    size_t fieldLimit(int field) const; // characters the on-screen keyboard may give
    // The slot whose name field has the keyboard focus (SBINPUT), -1 none.
    int editingField() const { return editing_; }
    // The on-screen keyboard (recomp, osk_view) gives the field its text (the field's rules).
    void setName(int field, const std::string& name);

    // Recomp extension (not in rally.exe): "Computer spielen alle Karten"
    // ([Extensions] ComputerExtraCards) between stop and star; a click or F9 (a key
    // PLAYER does not use, seg1:0C7A) toggles it.
    void setExtraCards(bool on) { extraCards_ = on; }
    bool extraCards() const { return extraCards_; }

    // RECOMP ADDITION (user decision 2026-12-02, src/player_lobby.hpp): PLAYER as the host's
    // network lobby ("Mehrspieler > Spiel eröffnen" of the new-game choice). The strip
    // between stop and star then shows the lobby's line and the first waiting joiner with
    // Annehmen / Ablehnen; the drivers come from the host's slots (HostDriver asks the game
    // window to cycle one). The two answers are SBBUTTON siblings below the original ones in
    // the z-order, so the arrows (and the pad) reach them past the last driver; no new key.
    // Outside host mode PLAYER is unchanged.
    void setHostView(const PlayerHostView& view);
    void leaveHost(); // back to PLAYER's own drivers; network drivers become off
    bool hostMode() const { return host_.active; }
    // RECOMP ADDITION: PLAYER as the joiner's window ("Mehrspieler > Spiel beitreten"):
    // the address and the own name as SBINPUT-style fields in the strip, the star connects
    // (Result::Start), Stop / Escape cancel; once connected the drivers and names show the
    // host's assignment read-only (src/player_lobby.hpp PlayerClientView).
    void openClient(const std::string& address, const std::string& name);
    void setClientView(const PlayerClientView& view);
    bool clientMode() const { return client_.active; }
    const std::string& address() const { return address_; }
    const std::string& ownName() const { return ownName_; }
    // A network player's name field (host mode) or every driver's (client mode) shows the
    // lobby's name and takes no text.
    bool fieldReadOnly(int field) const {
        if (field < 0 || field >= kPlayerSlots) return false;
        return client_.active || (host_.active && host_.network[size_t(field)]);
    }
    enum class Result { None, Start, Cancel, HostDriver, Accept, Refuse };
    Result handle(const SDL_Event& event);
    int resultSlot() const { return resultSlot_; } // HostDriver: the slot
    int resultPeer() const { return resultPeer_; } // Accept / Refuse: the joiner shown
    // The SBBUTTON sound of the last handled event for channel 2, -1 none.
    int takeSound() { const int s = sound_; sound_ = -1; return s; }
    void draw();

private:
    SDL_Texture* bitmap(const std::string& file);
    bool anyPlayer() const;

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    TextRenderer& text_;
    SetupGeometry geometry_;
    std::map<std::string, Texture> cache_;
    bool open_ = false;
    std::array<uint8_t, kPlayerSlots> status_{};
    std::array<std::string, kPlayerSlots> names_{};
    int editing_ = -1; // name field with the keyboard focus
    SbButtonGroup buttons_; // ids: slot, kStar, kStop, kName + slot (fields)
    int sound_ = -1;
    bool extraCards_ = false;
    PlayerHostView host_;
    PlayerClientView client_;
    std::string address_, ownName_; // client mode's fields
    std::string& fieldRef(int field);
    bool originalId(int id) const;
    void drawClientField(int field, const std::string& label);
    void drawClient();
    int resultSlot_ = -1, resultPeer_ = 0;
    std::vector<int> strip_; // the strip's entry ids in the button group
    SDL_Rect extraRect() const;
    SDL_Rect stripRow(int row) const;
    SDL_Rect entryRect(int id) const;
    std::vector<int> stripEntries() const;
    void rebuildStrip();
    Result press(int id);
    uint8_t picture(int slot) const;
    void drawEntry(int id, const std::string& label);
    void drawNetworkMarker(const SDL_Rect& driver);
    void stopEditing();
    void followFocus();
};

} // namespace dtvr
