// SPDX-License-Identifier: GPL-3.0-only
// The panel right of the map in the game window: PORTRAIT with NICKNAME, the hand
// stack under it and PLINFO (split from game_screen.cpp).
#include "game_screen.hpp"

#include "panel.hpp"

namespace fs = std::filesystem;

namespace dtvr {
namespace {

SDL_Rect toSdl(const ScreenRect& r) { return {r.x, r.y, r.w, r.h}; }

} // namespace

void GameScreen::drawPortrait() {
    // PORTRAIT (seg2:2E38): bmp/<n>/P<status>/<letter>p.bmp, "pd" while the driver
    // carries Dr. Drago (seg2:2FCC); the window is the bitmap plus 16 (seg2:2EEC).
    const int p = shownPlayer();
    const int status = game_.portraitStatus(p); // seg2:2F50: P1 while DS:10 = 1
    const bool drago = game_.drago().holder == p;
    const std::string name = std::string(1, kPortraitLetters[p]) + (drago ? "pd.bmp" : "p.bmp");
    SDL_Texture* portrait = art(fs::path("bmp") / std::to_string(layout_.artDir) / ("P" + std::to_string(status)) / name);
    if (!portrait) return;
    int w = 0, h = 0;
    SDL_QueryTexture(portrait, nullptr, nullptr, &w, &h);
    const ScreenRect r = layout_.portrait();
    // The window is the bitmap plus 16: the 8-pixel border of seg6:1A68 (seg2:30B8).
    const SDL_Rect window{r.x, r.y, w + 16, h + 16};
    portraitWindow_ = window;
    drawWindowBorder(renderer_, [this](const std::string& n) { return sprite(n); }, window, BorderSize::Thin);
    const SDL_Rect target{r.x + 8, r.y + 8, w, h};
    SDL_RenderCopy(renderer_, portrait, nullptr, &target);
    // NICKNAME (seg2:3700 / procedure seg2:3852): bmp/<n>/mess.bmp centred under the
    // portrait window, 5 pixels below it; the driver's name centred on one line
    // (DT 0x125) in white (0xFF) with the shadow of seg2:314A, weight 600 at
    // 13 / 12 / 11 (by seg6:12FA), the client rectangle's top moved up by 3.
    SDL_Texture* plate = art(fs::path("bmp") / std::to_string(layout_.artDir) / "mess.bmp");
    if (!plate) return;
    int pw = 0, ph = 0;
    SDL_QueryTexture(plate, nullptr, nullptr, &pw, &ph);
    const SDL_Rect nick{window.x + window.w / 2 - pw / 2, window.y + window.h + 5, pw, ph};
    SDL_RenderCopy(renderer_, plate, nullptr, &nick);
    static constexpr int kNickSize[3] = {13, 12, 11};
    const int res = layout_.resolution();
    TextStyle style{kNickSize[res], true, false, true, false, 1, SDL_Color{255, 255, 255, 255}};
    const int textH = text_.measure(game_.playerName(p), style).y;
    text_.draw(renderer_, game_.playerName(p), ScreenRect{nick.x, nick.y - 3 + (nick.h - textH) / 2, nick.w, textH},
               style);
}

void GameScreen::drawHandStack() {
    // seg3:0EE8 (turn start seg2:047D; again after the card window and the card shop):
    // every hand card as a disabled SBBUTTON with its picture, size 130 x 187 /
    // 102 x 145 / 82 x 117 by seg6:12FA; the stack, card width + (n - 1) * 3 wide, is
    // centred under the PORTRAIT window, starts at y = element 4 + (n - 1) * 3 and
    // each further slot lies 3 pixels right and 3 up. The card window replaces it
    // (seg3:0887 -> 0AFB). Earlier windows stay above later siblings, so slot order
    // runs from the top card down.
    if (cards_.isOpen() || portraitWindow_.w == 0) return;
    const int p = turnPlayer();
    if (p < 0) return;
    std::vector<int> types;
    for (int s = 0; s < 8; ++s)
        if (const int type = game_.deck().typeOfSlot(game_.hand(p)[size_t(s)]); type >= 0) types.push_back(type);
    if (types.empty()) return;
    static constexpr int kW[3] = {0x82, 0x66, 0x52}, kH[3] = {0xBB, 0x91, 0x75};
    const int res = layout_.resolution();
    const int n = int(types.size()), w = kW[res], h = kH[res];
    const int x0 = portraitWindow_.x + portraitWindow_.w / 2 - (w + (n - 1) * 3) / 2;
    const int y0 = layout_.elements[4][1] + (n - 1) * 3;
    if (hiddenHands_ >= 0 && p != hiddenHands_) { // recomp: another network player's hand
        for (int k = n - 1; k >= 0; --k) {
            const SDL_Rect back{x0 + 3 * k, y0 - 3 * k, w, h};
            SDL_SetRenderDrawColor(renderer_, 40, 52, 110, 255);
            SDL_RenderFillRect(renderer_, &back);
            SDL_SetRenderDrawColor(renderer_, 214, 170, 80, 255);
            for (int b = 0; b < 3; ++b) {
                const SDL_Rect f{back.x + b, back.y + b, back.w - 2 * b, back.h - 2 * b};
                SDL_RenderDrawRect(renderer_, &f);
            }
        }
        TextStyle count;
        count.pixelHeight = h / 3;
        count.center = true;
        count.color = SDL_Color{214, 170, 80, 255};
        text_.draw(renderer_, std::to_string(n), ScreenRect{x0, y0 - 3 * (n - 1) + h / 3, w, h / 3}, count);
        return;
    }
    for (int k = n - 1; k >= 0; --k) {
        char name[32];
        std::snprintf(name, sizeof name, "%dcard_%02d.bmp", layout_.artDir, types[size_t(k)] + 1);
        SDL_Texture* card = art(fs::path("bmp") / std::to_string(layout_.artDir) / languageDir(language_) / name);
        if (!card) continue;
        const SDL_Rect dst{x0 + 3 * k, y0 - 3 * k, w, h};
        SDL_RenderCopy(renderer_, card, nullptr, &dst);
    }
}

void GameScreen::drawPlayerInfo() {
    // PLINFO (seg5:6119) at table index 9 with the packed size of index 3: info.bmp,
    // then the slots of DS:3936 (seg5:61C5).
    SDL_Texture* info = art(fs::path("bmp") / std::to_string(layout_.artDir) / "info.bmp");
    if (!info) return;
    const ScreenRect panel = layout_.playerInfo();
    const SDL_Rect target = toSdl(panel);
    SDL_RenderCopy(renderer_, info, nullptr, &target);
    // While the balloon flies the panel shows what it painted before (no seg5:607B in
    // seg3:28ED or seg3:3277-3361); afterwards it follows the game again.
    // seg2:1592 / 1424: seg5:607B(-1) after the stop's town dialog.
    if (estatesSeen_ && !estates_.isOpen()) panelDistance_.repaintAll();
    estatesSeen_ = estates_.isOpen();
    if (!carrying() || !panelPainted_) { // a flight in the game's first frame: the live values
        const int shown = shownPlayer();
        const int live = shown >= 0 ? game_.playerField(shown) : -1;
        panelShown_ = playerInfo(game_, board_, towns_, texts_, labelField_, shown, panelDistance_.field(shown, live));
        panelPainted_ = true;
    }
    const PlayerInfo& pi = panelShown_;
    const int res = layout_.resolution();
    static constexpr int kItalic[3] = {24, 19, 16}, kRegular[3] = {18, 15, 12}; // seg5:622F
    auto slot = [&](int i) {
        ScreenRect r = panelSlot(layout_, i);
        r.x += panel.x;
        r.y += panel.y;
        return r;
    };
    const SDL_Color white{255, 255, 255, 255}, brown{67, 27, 0, 255}; // palette 0xFF and 0x45
    TextStyle headline{kItalic[res], true, true, true, false, 2, white};      // slots 0, 1 (0x121, shadow 2)
    TextStyle line{kRegular[res], true, false, false, false, 0, brown};       // slots 2, 4, 6
    text_.draw(renderer_, pi.monthLine, slot(0), headline);
    text_.draw(renderer_, pi.money, slot(1), headline);
    text_.draw(renderer_, pi.destination, slot(2), line);
    text_.draw(renderer_, pi.stepsLabel, slot(4), line);
    text_.draw(renderer_, pi.fieldKind, slot(6), line);
    auto digits = [&](const std::array<int, 2>& d, const ScreenRect& r) { // seg5:69DC: second at x + its width
        SDL_Texture* tens = sprite("zahl_" + std::to_string(d[0]));
        SDL_Texture* units = sprite("zahl_" + std::to_string(d[1]));
        int w = 0, h = 0;
        if (tens) { SDL_QueryTexture(tens, nullptr, nullptr, &w, &h); SDL_Rect t{r.x, r.y, w, h}; SDL_RenderCopy(renderer_, tens, nullptr, &t); }
        if (units) { SDL_QueryTexture(units, nullptr, nullptr, &w, &h); SDL_Rect t{r.x + w, r.y, w, h}; SDL_RenderCopy(renderer_, units, nullptr, &t); }
    };
    digits(pi.distance, slot(3));
    digits(pi.steps, slot(5));
    if (SDL_Texture* icon = pi.fieldIcon.empty() ? nullptr : sprite(pi.fieldIcon)) {
        int w = 0, h = 0;
        SDL_QueryTexture(icon, nullptr, nullptr, &w, &h);
        const ScreenRect r = slot(7);
        const SDL_Rect t{r.x, r.y, w, h};
        SDL_RenderCopy(renderer_, icon, nullptr, &t);
    }
}

} // namespace dtvr
