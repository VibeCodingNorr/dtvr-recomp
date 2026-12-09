// SPDX-License-Identifier: GPL-3.0-only
// The card shop of the violet card fields (seg3:4437, procedure seg3:4640, paint
// seg3:4D0E / 5234 / 553C; round 52): header with Kaufen / Verkaufen / Beenden,
// the offers or the own hand as card pictures of butt/<lang>/bcards.sbs, and an
// info line with the chosen card's name, price and the cash. Evidence in
// docs/formats.md "Card shop".
#pragma once

#include "game.hpp"
#include "layout.hpp"
#include "sdl_assets.hpp"
#include "text.hpp"

#include <SDL.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dtvr {

class CardShopView {
public:
    CardShopView(SDL_Renderer* renderer, const std::filesystem::path& root, char language, const ScreenLayout& layout,
                 const std::map<int, std::string>& texts, TextRenderer& text);
    void open(const TableState& game);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }

    struct Action {
        enum class Kind { None, Buy, Sell, Close } kind = Kind::None;
        int value = -1; // card type to buy or hand slot to sell
        int sound = -1; // seg1:2C9B sound number for this event (2 Plopp02, 7 Zaehler2)
    };
    Action handle(const SDL_Event& event, const TableState& game);
    // After a successful sale (seg3:49E0 ff.): the list is rebuilt and a selection past
    // its end moves to the last card (0xFF when empty). Returns true when the hand is
    // empty: the shop then posts WM_KEYDOWN VK_BACK to itself (seg3:4A1B-4A35), which the
    // caller queues as an event, so that seg1:00D2 drops it on a computer's turn.
    bool afterSale(const TableState& game);
    // The same with the item count and the hand after the sale given (a network client's
    // window: the host's, ComputerStepMessage).
    int itemCount(const TableState& game) const { return int(items(game).size()); } // seg3:49EB's count
    bool afterSale(int count, bool handEmpty) {
        if (selected_ >= count) selected_ = count - 1; // seg3:49EB
        return handEmpty;                                // seg3:4A1B
    }
    void draw(const TableState& game);
    // The info line seg3:553C: the cash (+0x42) right-aligned in every mode (seg3:5736-57A6),
    // the chosen entry's name and price only in buy / sell mode (seg3:562C) on a listed entry.
    // A selection one past the list (after buying the last copy of the last listed type,
    // seg3:48D7) stands on an entry whose type seg3:5813 cleared to 0xFF; rally.exe then
    // loads text 12255, which rally_d.dat lacks, and the value of DS:3CA6 (docs/formats.md
    // "Card shop"): not rebuilt (unverified), the left part stays empty.
    struct InfoLine {
        int type = -1;      // the entry's card type, -1 for no name and price
        double price = 0.0; // value, halved by DS:8646 when selling
    };
    InfoLine infoLine(const TableState& game) const;
    // seg3:4266 (the computer's plan) reads and sets these without arrow keys:
    bool modeOpen() const { return mode_ != 0; }                        // DS:9C82
    int activeChoice() const { return mode_ == 1 ? 0 : mode_ == 2 ? 1 : 0xFF; } // DS:3FBC
    // DS:9C9A = choice and seg3:5231 repaints the header (seg3:4347 / 4383).
    void chooseHeader(int choice) { if (open_ && mode_ == 0 && choice >= 0 && choice <= 2) choice_ = choice; }
    // DS:A0EA = index, seg3:517A repaints the old and new card, seg3:553C the info line.
    void chooseCard(int index) { if (open_ && mode_ != 0) selected_ = index; }

    // The window's rectangle for the network game's input (input_anchor.hpp).
    SDL_Rect inputFrame() const { return box(); }
private:
    struct Item { int type; int value; }; // offer: deck position; hand: slot
    std::vector<Item> items(const TableState& game) const;
    SDL_Rect box() const;
    std::string text(int id) const;
    Action enter(const TableState& game);

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    char language_; // the lan.inf letter DS:A0F0 (seg5:028C)
    const ScreenLayout& layout_; // shared; the widescreen switch changes it
    const std::map<int, std::string>& texts_;
    TextRenderer& text_;
    std::map<std::string, Texture> frames_;
    bool open_ = false;
    int mode_ = 0;     // DS:9C82: 0 choose, 1 buy, 2 sell
    int choice_ = 0;   // DS:9C9A: 0 Kaufen, 1 Verkaufen, 2 Beenden
    int selected_ = -1; // DS:A0EA
};

} // namespace dtvr
