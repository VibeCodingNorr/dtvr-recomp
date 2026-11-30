// SPDX-License-Identifier: GPL-3.0-only
// The route arrows beside the resting vehicle (seg2:482C / 4AD8 / 49CB).
#include "route_arrows.hpp"
#include "rules.hpp"

#include <cstdio>
#include <cstring>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool shows(const RouteArrows& a, bool up, bool right, bool down, bool left) {
    return a.shown[0] == up && a.shown[1] == right && a.shown[2] == down && a.shown[3] == left;
}

int main() {
    // Field 0 with links up 1, right 2, down 3, none to the left.
    Board b;
    b.fields.resize(4);
    b.fields[0].next = {1, 2, 3, Field::kNone};
    {
        const std::vector<uint16_t> d{5, 4, 6, 0xFFFF};
        CHECK(shows(routeArrows(b, d, 0), true, false, false, false)); // only the closer link
    }
    {
        const std::vector<uint16_t> d{5, 4, 4, 0xFFFF};
        CHECK(shows(routeArrows(b, d, 0), true, true, false, false)); // every closer link, not only the first
    }
    {
        const std::vector<uint16_t> d{5, 5, 0xFFFF, 6};
        CHECK(!routeArrows(b, d, 0).any()); // equal, farther and unreached links show none
    }
    {
        // Unreached field (0xFFFF): every reached neighbour is closer (unsigned compare).
        const std::vector<uint16_t> d{0xFFFF, 3, 0xFFFF, 7};
        CHECK(shows(routeArrows(b, d, 0), true, false, true, false));
    }
    {
        // On the destination all four slots, also where no link leads (seg2:4850).
        const std::vector<uint16_t> d{0, 1, 1, 1};
        const RouteArrows a = routeArrows(b, d, 0);
        CHECK(a.all());
        CHECK(std::strcmp(routeArrowSprite(0, a, false), "PR2") == 0); // DS:1B4A: pointing inward
        CHECK(std::strcmp(routeArrowSprite(1, a, false), "PR3") == 0);
        CHECK(std::strcmp(routeArrowSprite(2, a, false), "PR0") == 0);
        CHECK(std::strcmp(routeArrowSprite(3, a, false), "PR1") == 0);
        CHECK(std::strcmp(routeArrowSprite(0, a, true), "PR0") == 0); // Umfeld (DS:169C): DS:1B2A
        CHECK(std::strcmp(routeArrowSprite(3, a, true), "PR3") == 0);
    }
    {
        RouteArrows a;
        a.shown = {false, true, false, false};
        CHECK(std::strcmp(routeArrowSprite(1, a, false), "PR1") == 0);
        CHECK(std::strcmp(routeArrowSprite(4, a, false), "") == 0);
    }
    // Malformed input: a field outside the board or the table shows nothing.
    CHECK(!routeArrows(b, std::vector<uint16_t>{0, 1, 1, 1}, 7).any());
    CHECK(!routeArrows(b, std::vector<uint16_t>{5}, 0).any());
    CHECK(!routeArrows(b, std::vector<uint16_t>{0, 1, 1, 1}, -1).any());

    // seg2:4888 / 48C7 (+13, +13) and seg2:49CB per slot.
    CHECK(routeArrowOffset(0).x == 13 && routeArrowOffset(0).y == 13 - 0x26);
    CHECK(routeArrowOffset(1).x == 13 + 0x20 && routeArrowOffset(1).y == 7);
    CHECK(routeArrowOffset(2).x == 13 && routeArrowOffset(2).y == 13 + 0x1A);
    CHECK(routeArrowOffset(3).x == 13 - 0x20 && routeArrowOffset(3).y == 7);

    // With the distance table of seg2:43A8 (rules.hpp): a line 0 - 1 - 2 - 3 left to
    // right, destination 3; every field points right, the destination inward.
    {
        Board line;
        line.fields.resize(4);
        for (int i = 0; i < 4; ++i) {
            line.fields[size_t(i)].x = uint8_t(i);
            line.fields[size_t(i)].next = {Field::kNone, int16_t(i < 3 ? i + 1 : -1), Field::kNone,
                                           int16_t(i > 0 ? i - 1 : -1)};
        }
        const std::vector<uint16_t> d = distanceTable(line, 3, 0);
        CHECK(shows(routeArrows(line, d, 0), false, true, false, false));
        CHECK(shows(routeArrows(line, d, 2), false, true, false, false));
        CHECK(routeArrows(line, d, 3).all());
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
