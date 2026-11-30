// SPDX-License-Identifier: GPL-3.0-only
// OPTION (seg1:ACE7): the star and the eight switches are its only buttons; stop.bmp
// is loaded (seg1:AEF2) but no window is created for it.
#include "options_view.hpp"

#include <cstdio>

using namespace dtvr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static OptionsView::Result click(OptionsView& view, const ScreenRect& r) {
    SDL_Event e{};
    e.type = SDL_MOUSEBUTTONDOWN;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = r.x + r.w / 2;
    e.button.y = r.y + r.h / 2;
    OptionsView::Result first = view.handle(e);
    e.type = SDL_MOUSEBUTTONUP;
    OptionsView::Result second = view.handle(e);
    return first != OptionsView::Result::None ? first : second;
}

int main() {
    TextRenderer text;
    for (int width : {640, 800, 1024}) {
        const ScreenLayout layout = layoutForCanvas(width);
        const SetupGeometry g = setupGeometry(layout.baseWidth, layout.edition);
        OptionsView view(nullptr, fs::path(), 'd', layout, text);
        view.open(Settings{});
        CHECK(click(view, g.stop) == OptionsView::Result::None); // no stop window
        CHECK(view.isOpen());
        CHECK(click(view, g.driver[0]) == OptionsView::Result::Toggled);
        CHECK(click(view, g.start) == OptionsView::Result::Close);  // the star: seg1:B539
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
