// SPDX-License-Identifier: GPL-3.0-only
// Card Risiko (round 19): seg7:674D with its window procedure at seg7:6BF0.
// Evidence in docs/formats.md, "Risiko and Nebel".
#include "game.hpp"

namespace dtvr {

void Game::startRisiko() {
    // seg2:6426(1, 5, 0): one reel; the result becomes DS:A778.
    int sum = 0;
    sum = spin(1, 5);
    risiko_.steps = sum;
    // The window's creation paint (UpdateWindow seg7:6829) runs with DS:9CA0 = 0
    // (seg7:677E, set to 1 only at 6857): seg7:6DAF skips the frame, 703B-709C fills the
    // DIB with index 0 and 70CB blits it. Nothing repaints before level 2's first toggle.
    risiko_.shownLight = RisikoState::kUnpainted;
    risiko_.shownButton = 0;
    phase_ = Phase::Risiko;
    messages_.push_back("Risiko: " + std::to_string(sum) + " Felder - druecken, wenn das Licht leuchtet");
    startRisikoLevel(2);
}

void Game::startRisikoLevel(int level) {
    // seg7:686E: the light starts lit with the level and the flags DS:A0EE / DS:A29E are
    // cleared (seg7:6874); the first pause follows (seg7:6888), then the tick counter
    // starts at rand() % 2 (seg7:68B7, seg10:1DDE is rand()). No other draw lies between,
    // so the rebuild draws it at the level start.
    risiko_.level = level;
    risiko_.light = level;
    risiko_.pending = 0;
    risiko_.firstWait = true;
    risiko_.ticks = rng_.rand() % 2;
}

int Game::risikoTickMs() const {
    // seg7:6984: (475 - 75 * level) / 10 pauses of seg6:0CDF(10); the first pause of
    // a level is (400 - 75 * level) / 10 (seg7:6888). One pause unit is taken as 10 ms.
    if (phase_ != Phase::Risiko) return 0;
    return ((risiko_.firstWait ? 400 : 475) - 75 * risiko_.level) / 10 * 10;
}

bool Game::risikoTick() {
    messages_.clear();
    if (phase_ != Phase::Risiko) return false;
    risiko_.firstWait = false;
    // seg7:68C5: after each wait the loop checks the window and the flags first; a set
    // flag leaves it (seg7:69B9) with the light unchanged and without a draw.
    if (risiko_.pending == 1) { scoreRisikoPress(); return true; }
    if (risiko_.pending == 2) { stopRisiko(); return true; }
    // seg7:68E0: dark -> lit with sound 0x16 on channel 1 (seg7:68EF), lit -> dark with
    // 0x15 on channel 0 (seg7:6906).
    risiko_.light = risiko_.light ? 0 : risiko_.level;
    sound(risiko_.light ? 1 : 0, risiko_.light ? 22 : 21);
    if (computerControls() && risiko_.ticks > 7) {              // seg7:6927
        // seg7:692F: a guess in the dark sometimes; SendMessage VK_RETURN (seg7:6957)
        // only sets DS:A29E, which the next check sees (seg7:68CE).
        if (rng_.rand() % 100 < 25 || risiko_.light != 0) {
            risiko_.pending = 1;
            risiko_.ticks = 0;                                  // seg7:695C
        }
    }
    // seg7:6961-6974: the repaint shows the new light and a computer's press at once
    // (the paint tests DS:A29E at seg7:6EDC); a human's flag cannot be set here, the
    // check at 68C5 would have left the loop.
    risiko_.shownLight = risiko_.light;
    risiko_.shownButton = risiko_.pending;
    ++risiko_.ticks;                                            // seg7:69B3
    return true;
}

bool Game::risikoPress() {
    // seg7:6C0D / 6C71 when the window procedure gets the key or click: it only sets
    // DS:A29E, and nothing while a flag is set; no repaint. A computer presses inside
    // risikoTick (SendMessage, seg7:6957); a human's input on a computer's turn is
    // dropped by seg1:00D2 before it reaches the window, so the command is refused.
    if (phase_ != Phase::Risiko || computerControls() || risiko_.pending) return false;
    risiko_.pending = 1;
    return true;
}

bool Game::risikoStop() {
    // seg7:6C0D: DS:A0EE, noticed like a press (seg7:68D7).
    if (phase_ != Phase::Risiko || computerControls() || risiko_.pending) return false;
    risiko_.pending = 2;
    return true;
}

void Game::scoreRisikoPress() {
    const int light = risiko_.light;
    risiko_.pending = 0;
    ++risikoPresses_;
    risikoPressLight_ = light;
    risikoPressButton_ = 1;
    // seg7:69B9 repaints with CHANCE pressed; the blink (6A76-6ABB) ends on the same image,
    // which stays through the next level's first wait (6874 clears the flags unpainted).
    risiko_.shownLight = light;
    risiko_.shownButton = 1;
    sound(2, light ? 24 : 23); // seg7:6A46: 0x18 while lit, 0x17 in the dark
    // seg7:6ABE: seg2:7F14(light * steps / (light - 1)); a dark light gives 0.
    risiko_.steps = light ? light * risiko_.steps / (light - 1) : 0;
    if (!light) {
        messages_.push_back("Risiko: im Dunkeln gedrueckt - alle Felder verloren (Text 41002)");
        risikoNotice(41002); // seg7:6AE3
        finishRisiko();
        return;
    }
    messages_.push_back("Risiko: " + std::to_string(risiko_.steps) + " Felder");
    if (risiko_.level >= 4) {                                   // seg7:6B3D: level 5 reached
        messages_.push_back("Risiko: alles gewonnen, viermal so viel (Text 41003)");
        risikoNotice(41003); // seg7:6B52
        finishRisiko();
        return;
    }
    startRisikoLevel(risiko_.level + 1);
}

void Game::stopRisiko() {
    risiko_.pending = 0;
    ++risikoPresses_;
    risikoPressLight_ = risiko_.light; // seg7:69B9 repaints with STOP pressed and this light
    risikoPressButton_ = 2;
    messages_.push_back("Risiko: aufgehoert mit " + std::to_string(risiko_.steps) + " Feldern (Text 41001)");
    risikoNotice(41001); // seg7:69DE
    finishRisiko();
}

void Game::risikoNotice(int text) {
    // seg6:51EA runs inside the Risiko loop, before nextPlayer (seg7:6BC2 -> seg2:06FC):
    // DS:94E2 is still the driver, so the message window waits for his key (seg6:0FB4 asks
    // seg2:5C02 about him), seg1:00D2 passes his input and his portrait and hand stay.
    Notice n{text, {playerArg(current_)}};
    n.candidate = n.started = current_;
    pushNotice(std::move(n));
}

void Game::finishRisiko() {
    // seg7:6BB9: no steps left -> nextPlayer, otherwise drive (seg2:61B7).
    const int steps = risiko_.steps;
    risiko_ = RisikoState{};
    if (steps == 0) {
        phase_ = Phase::Roll;
        advanceTurn();
        return;
    }
    startMove(steps); // seg7:6BCE -> seg2:61B7
}

} // namespace dtvr
