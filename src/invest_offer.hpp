// SPDX-License-Identifier: GPL-3.0-only
// The state and keys of the investment offer's window (procedure seg8:7098, round
// invest-window), without SDL. Evidence in docs/formats.md "Investment offer".
#pragma once

namespace dtvr {

struct InvestOffer {
    enum class Key { Left, Right, Up, Down, Return, Back, Escape };
    struct Result { bool done = false; int amount = 0; int sound = -1; }; // amount 0: declined; sound on channel 2

    int choice = 0;       // DS:8D5A: 0 Ja, 1 Nein (seg8:75E2)
    bool asking = false;  // DS:8D5B: after Ja the amount (seg8:75E7)
    int amount = 10000;   // DS:9ED0 = DS:8776 (seg8:75EC-75F9)
    double cash = 0;      // the player's cash +0x42

    void reset(double playerCash) { choice = 0; asking = false; amount = 10000; cash = playerCash; }

    // WM_KEYDOWN, seg8:73AB.
    Result key(Key k) {
        Result r;
        switch (k) {
        case Key::Left:  r.sound = 2; choice = 0; break;   // 0x25 -> 7242: Plopp02, DS:8D5A = 0
        case Key::Right: r.sound = 2; choice = 1; break;   // 0x27 -> 7258: Plopp02, DS:8D5A = 1
        case Key::Up:                                       // 0x26 -> 71CD
            if (amount + 1000 <= cash) amount += 1000;      // 71DA-7204: amount + 1000 <= cash
            else r.sound = 7;                               // 7231: Zaehler2
            break;
        case Key::Down:                                     // 0x28 -> 716B
            if (amount - 1000 > 0) amount -= 1000;          // 7170-718F: amount - 1000 > 0 (DS:870E)
            else r.sound = 7;                               // 71BC
            break;
        case Key::Return: return confirm();                 // 0x0D -> 726E
        case Key::Back: case Key::Escape:                   // 0x08 / 0x1B -> 714C
            r.sound = 7;
            r.done = true;
            break;
        }
        return r;
    }

    // seg8:726E: the choice decides; a click on Ja / Nein sets DS:8D5A and posts Return
    // (seg8:70E6 / 712A), so it ends here as well.
    Result confirm() {
        Result r;
        if (!asking) {
            if (choice == 0) { r.sound = 2; asking = true; }  // 727F: Plopp02, DS:8D5B = 1
            else { r.sound = 7; r.done = true; }              // 72A3: Zaehler2, DestroyWindow
            return r;
        }
        if (choice == 0) { r.sound = 2; r.done = true; r.amount = amount; } // 72D3 .. 7378: invest
        else { r.sound = 7; r.done = true; }                                // 7380: declined
        return r;
    }
};

} // namespace dtvr
