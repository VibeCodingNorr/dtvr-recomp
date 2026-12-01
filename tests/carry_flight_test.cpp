// SPDX-License-Identifier: GPL-3.0-only
// The Tschüss / Flugzeug balloon of seg3:28ED: start points, approach, flight away.
#include "carry_flight.hpp"

#include <cstdio>
#include <cstdlib>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    const CarryView view{1600, 800, 319, 201}; // odd sizes: halves rounded towards zero

    // seg3:2985-2A34: the four start points relative to the view, by random(3) = 0..3.
    {
        CarryFlight f;
        f.start(0, view, 0, 0);
        CHECK(f.x() == 1600 + 159 && f.y() == 800 - 100 && f.phase() == CarryFlight::Phase::Approach);
        f.start(1, view, 0, 0);
        CHECK(f.x() == 1600 + 319 + 100 && f.y() == 800 + 100);
        f.start(2, view, 0, 0);
        CHECK(f.x() == 1600 + 159 && f.y() == 800 + 201 + 100);
        f.start(3, view, 0, 0);
        CHECK(f.x() == 1600 - 100 && f.y() == 800 + 100);
    }
    // seg2:4766: the view inflated by five, compared inclusively.
    {
        CHECK(carryRectInView(1600 + 319 + 5, 900, 2000, 950, view));
        CHECK(!carryRectInView(1600 + 319 + 6, 900, 2000, 950, view));
        CHECK(carryRectInView(1000, 500, 1595, 795, view));
        CHECK(!carryRectInView(1000, 500, 1594, 795, view));
    }
    // Approach (seg3:2AB6-2B77): two pixels per axis while that axis is 6 or more away;
    // the basket (x + 0x11, y + 0x5A) ends within 6 pixels of the vehicle (minus +0x2E).
    {
        CarryFlight f;
        f.start(0, view, 20, 50); // the hidden field at cell (20, 50): up and left
        int vx = 1700, vy = 900;
        const int lift = 4;
        int frames = 0;
        int lastX = f.x(), lastY = f.y();
        while (f.phase() == CarryFlight::Phase::Approach && frames++ < 1000) {
            f.frame(vx, vy, lift);
            CHECK(std::abs(f.x() - lastX) <= 2 && std::abs(f.y() - lastY) <= 2);
            lastX = f.x(), lastY = f.y();
        }
        CHECK(f.phase() == CarryFlight::Phase::Away && f.carried());
        CHECK(vx == 1700 && vy == 900); // the vehicle waits
        CHECK(std::abs(f.x() + CarryFlight::kBasketX - vx) < 6);
        CHECK(std::abs(f.y() + CarryFlight::kBasketY - (vy - lift)) < 6);
        CHECK(f.direction() == 8); // seg2:ADAB: up-left towards (320, 800)
        // Flight away (seg3:2C28-2CB1): balloon and vehicle together, until out of view.
        const int bx = f.x(), by = f.y();
        int n = 0;
        while (f.phase() == CarryFlight::Phase::Away && n++ < 1000) f.frame(vx, vy, lift);
        CHECK(f.phase() == CarryFlight::Phase::Done && !f.carried());
        CHECK(f.x() - bx == vx - 1700 && f.y() - by == vy - 900 && vx < 1700 && vy < 900);
        CHECK(!carryRectInView(f.x() - 5, f.y() - 5, f.x() + 0x50, f.y() + 0xA8, view));
        CHECK(carryRectInView(f.x() + 2 - 5, f.y() + 2 - 5, f.x() + 2 + 0x50, f.y() + 2 + 0xA8, view));
    }
    // Straight from the right: only x moves while y is already near.
    {
        CarryFlight f;
        f.start(1, view, 200, 50);
        int vx = 1700, vy = 800 + 100 + CarryFlight::kBasketY;
        f.frame(vx, vy, 0);
        CHECK(f.x() == 1600 + 319 + 100 - 2 && f.y() == 800 + 100);
    }

    // seg3:2B38 / 2B4B: an axis 6 away still steps, 5 away stays; the pick-up needs both
    // under 6 before the step (seg3:2B5E compares the distances measured before it).
    {
        CarryFlight f;
        f.start(3, view, 300, 56); // left start point; the field lies to the right
        const int bx = f.x() + CarryFlight::kBasketX, by = f.y() + CarryFlight::kBasketY;
        int vx = bx + 6, vy = by + 5;
        f.frame(vx, vy, 0);
        CHECK(f.x() + CarryFlight::kBasketX == bx + 2 && f.y() + CarryFlight::kBasketY == by); // direction 4, y stays
        CHECK(f.phase() == CarryFlight::Phase::Approach);
        CarryFlight g;
        g.start(3, view, 300, 56);
        vx = bx + 5, vy = by - 5;
        g.frame(vx, vy, 0);
        CHECK(g.x() + CarryFlight::kBasketX == bx && g.y() + CarryFlight::kBasketY == by);
        CHECK(g.phase() == CarryFlight::Phase::Away);
        // seg2:ADAB: the field cell (300, 56) -> (4800, 896) lies right of and above the
        // basket (1517, 990): direction 2 (up-right).
        CHECK(g.direction() == 2);
        // The vehicle moves with the balloon, one step per frame.
        const int ox = vx, oy = vy;
        g.frame(vx, vy, 0);
        CHECK(vx - ox == 2 && vy - oy == -2 && g.x() + CarryFlight::kBasketX == bx + 2);
        g.finish();
        CHECK(g.phase() == CarryFlight::Phase::Idle && !g.active());
    }

    if (failures) std::fprintf(stderr, "carry_flight_test: %d failures\n", failures);
    else std::puts("carry_flight_test: OK");
    return failures ? 1 : 0;
}
