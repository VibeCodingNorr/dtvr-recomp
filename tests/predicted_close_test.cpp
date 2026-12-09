// SPDX-License-Identifier: GPL-3.0-only
// The guard of a forced sale or an investment offer a network window closed on a predicted
// command (src/predicted_close.hpp): it holds until the cause ends, and ends when the host
// refused the command (the owner's own answer, or another window's state after the owner's
// InputDone).
#include "predicted_close.hpp"

#include <cstdio>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    { // nothing closed: nothing held
        PredictedClose f;
        f.update(true, 3, 10, false, false);
        CHECK(!f.holds(3));
    }
    { // the owner's machine: held until the answer; accepted, the state ends the forced sale
        PredictedClose f;
        f.close(3, 42);
        f.update(true, 3, 10, false, false);
        CHECK(f.holds(3) && !f.holds(4));
        f.update(true, 3, 10, true, true); // accepted, its state not here yet: still held
        CHECK(f.holds(3));
        f.update(false, 4, 12, true, true);
        CHECK(!f.holds(3) && f.command() == 0);
    }
    { // the owner's machine: refused (or the rule said no): the dialog may open again
        PredictedClose f;
        f.close(3, 42);
        f.update(true, 3, 10, true, false);
        CHECK(!f.holds(3));
    }
    { // another window: held until its state reaches the owner's InputDone
        PredictedClose f;
        f.close(5, 0);
        f.update(true, 5, 20, false, false);
        CHECK(f.holds(5));
        f.ownerDone(22);
        f.update(true, 5, 21, false, false); // the state of the done not here yet
        CHECK(f.holds(5));
        f.update(true, 5, 22, false, false); // there, and the forced sale still stands: refused
        CHECK(!f.holds(5));
    }
    { // another window: accepted, the forced sale ends with the state
        PredictedClose f;
        f.close(5, 0);
        f.ownerDone(23);
        f.update(false, 6, 23, false, false);
        CHECK(!f.holds(5) && !f.holds(6));
    }
    { // a done before any close is not taken; a new close forgets the old done
        PredictedClose f;
        f.ownerDone(30);
        f.close(7, 0);
        f.update(true, 7, 31, false, false);
        CHECK(f.holds(7));
    }
    { // the offer (round mp-net-parity8): an Invest the host refused as stale opens it again
        PredictedClose f;
        f.close(9, 77);
        f.update(true, 9, 40, false, false); // no answer yet
        CHECK(f.holds(9));
        f.update(true, 9, 40, true, false); // refused (StaleRevision: not accepted)
        CHECK(!f.holds(9));
    }
    { // the offer: the decline after an Invest the rule refused is the one watched; accepted,
      // the offer ends with its state
        PredictedClose f;
        f.close(9, 78);
        f.update(true, 9, 40, true, true);
        CHECK(f.holds(9));
        f.update(false, 9, 41, true, true);
        CHECK(!f.holds(9));
    }
    { // a later turn's cause is never held by an old close
        PredictedClose f;
        f.close(9, 0);
        CHECK(!f.holds(10));
        f.update(true, 10, 50, false, false);
        CHECK(f.holds(9) && !f.holds(10));
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
