// SPDX-License-Identifier: GPL-3.0-only
// The Risiko window's input (seg7:6BF0): keys of WM_KEYDOWN (seg7:6C0D) and the
// button areas of WM_LBUTTONDOWN (seg7:6C71).
#include "risiko_view.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    for (SDL_Keycode k : {SDLK_RETURN, SDLK_KP_ENTER, SDLK_SPACE, SDLK_c}) CHECK(RisikoView::keyButton(k) == 1);
    for (SDL_Keycode k : {SDLK_ESCAPE, SDLK_BACKSPACE, SDLK_s}) CHECK(RisikoView::keyButton(k) == 2);
    for (SDL_Keycode k : {SDLK_a, SDLK_UP, SDLK_F8, SDLK_TAB, SDLK_1}) CHECK(RisikoView::keyButton(k) == 0);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
