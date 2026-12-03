// SPDX-License-Identifier: GPL-3.0-only
// PLAYER's own keys (seg1:0C35 -> 0C7A): F1-F8 send the driver's command 0x1392 + n
// (seg1:0C5B), F10 the star's 0x139A when a slot is in play (seg1:0C3B); the name
// fields keep them (SBINPUT seg1:21E5). Recomp: the network lobby's host and joiner.
#include "setup_view.hpp"

#include <cstdio>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static SDL_Event keyDown(SDL_Keycode key, bool repeat = false) {
    SDL_Event e{};
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = key;
    e.key.repeat = repeat ? 1 : 0;
    return e;
}

static SDL_Event click(const ScreenRect& r, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = r.x + r.w / 2;
    e.button.y = r.y + r.h / 2;
    return e;
}

int main() {
    TextRenderer text;
    const ScreenLayout layout = layoutForCanvas(640);
    const SetupGeometry g = setupGeometry(layout.baseWidth, layout.edition);
    std::array<std::string, kPlayerSlots> names{};

    { // Single player: F2 cycles driver 1 0 -> 1 -> 2 -> 0, silently (no SBBUTTON press).
        SetupView view(nullptr, fs::path(), layout, text);
        view.open({}, names);
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::None); // seg2:0368 = 0
        CHECK(view.handle(keyDown(SDLK_F2)) == SetupView::Result::None);
        CHECK(view.status()[1] == 1);
        CHECK(view.takeSound() == -1);
        view.handle(keyDown(SDLK_F2, true)); // Windows repeats WM_KEYDOWN
        CHECK(view.status()[1] == 2);
        view.handle(keyDown(SDLK_F2));
        CHECK(view.status()[1] == 0);
        view.handle(keyDown(SDLK_F8));
        CHECK(view.status()[7] == 1);
        // F9 is the recomp switch, not a driver; F11 / F12 nothing here.
        view.handle(keyDown(SDLK_F9));
        CHECK(view.extraCards());
        CHECK(view.status()[7] == 1 && view.status()[0] == 0);
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::Start); // seg1:0C3B
    }
    { // A name field has the focus: SBINPUT keeps F1-F10 (seg1:21E5).
        SetupView view(nullptr, fs::path(), layout, text);
        std::array<uint8_t, kPlayerSlots> status{};
        status[0] = 1;
        view.open(status, names);
        view.handle(click(g.name[3], true));
        CHECK(view.editingField() == 3);
        view.handle(keyDown(SDLK_F4));
        CHECK(view.status()[3] == 0);
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::None);
        SDL_StopTextInput();
    }
    { // Return (seg1:0FD7, bit 8 of +0x1B1 set at seg1:0576 / 0634): the focused button
      // acts with Plopp02; from a name field it only moves the focus (seg1:2144 / 0C74).
        SetupView view(nullptr, fs::path(), layout, text);
        std::array<uint8_t, kPlayerSlots> status{};
        status[0] = 1;
        view.open(status, names); // the star has the focus (seg1:0409)
        view.handle(click(g.driver[2], true));
        view.handle(click(g.driver[2], false));
        CHECK(view.status()[2] == 1);
        view.takeSound();
        CHECK(view.handle(keyDown(SDLK_RETURN)) == SetupView::Result::None); // driver 2 again
        CHECK(view.status()[2] == 2);
        CHECK(view.takeSound() == 2);
        view.handle(click(g.name[5], true));
        CHECK(view.handle(keyDown(SDLK_RETURN)) == SetupView::Result::None);
        CHECK(view.editingField() < 0); // the focus went on to a button
        SDL_StopTextInput();
        view.handle(click(g.start, true));
        CHECK(view.handle(keyDown(SDLK_RETURN)) == SetupView::Result::Start);
        view.handle(click(g.stop, true));
        CHECK(view.handle(keyDown(SDLK_KP_ENTER)) == SetupView::Result::Cancel);
    }
    { // Host lobby: an F key is the host's click on that driver / the star.
        SetupView view(nullptr, fs::path(), layout, text);
        view.open({}, names);
        PlayerHostView host;
        host.canStart = false;
        view.setHostView(host);
        CHECK(view.handle(keyDown(SDLK_F3)) == SetupView::Result::HostDriver);
        CHECK(view.resultSlot() == 2);
        CHECK(view.handle(keyDown(SDLK_F3, true)) == SetupView::Result::None); // no repeat
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::None);
        host.canStart = true;
        view.setHostView(host);
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::Start);
        // The same as the click on driver 2.
        view.handle(click(g.driver[2], true));
        CHECK(view.handle(click(g.driver[2], false)) == SetupView::Result::HostDriver && view.resultSlot() == 2);
    }
    { // Joiner: F1-F8 as his click on the driver (ask for it, or sound 7); F10 nothing.
        SetupView view(nullptr, fs::path(), layout, text);
        view.open({}, names);
        PlayerClientView client;
        client.selectable[4] = true;
        view.setClientView(client);
        CHECK(view.handle(keyDown(SDLK_F5)) == SetupView::Result::SeatRequest && view.resultSlot() == 4);
        CHECK(view.handle(keyDown(SDLK_F1)) == SetupView::Result::None);
        CHECK(view.takeSound() == 7);
        CHECK(view.handle(keyDown(SDLK_F10)) == SetupView::Result::None);
        view.handle(keyDown(SDLK_F9));
        CHECK(!view.extraCards()); // the host's rules
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
