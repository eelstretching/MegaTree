// Checks LeapColors' picks on a computer: the same start time always makes
// the same pick (so every prop agrees), about one run in four is a rainbow,
// every Christmas pick leads with red or green, and stripes in turn wrap
// round seamlessly. Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -Ishow/include -isystem ../PicoLEDs/include
//       -isystem ../PicoLEDs/sim/stubs show/test/test_leap_colors.cpp
//       -o /tmp/test_leap_colors
//   /tmp/test_leap_colors
//
// Stands in a director that never forces the rainbow.

#include <stdio.h>
#include <stdlib.h>

#define SHOWDIRECTOR_H
namespace show {
class ShowDirector {
   public:
    bool rainbowLeap() const { return false; }
};
}  // namespace show

// The library's own file, built here without its warnings.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreorder"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wtype-limits"
#include "../../../PicoLEDs/src/ArrayColorMap.cpp"
#pragma GCC diagnostic pop
#include "../src/LeapColors.cpp"

using namespace show;

static int failures = 0;
static void check(bool ok, const char* what, uint64_t s) {
    if (!ok) {
        printf("FAIL: %s (start %llu s)\n", what, (unsigned long long)s);
        failures++;
    }
}

static bool same(ColorMap* a, ColorMap* b, int n) {
    for (int i = 0; i < n; i++) {
        if (!(a->getColor(i) == b->getColor(i))) {
            return false;
        }
    }
    return true;
}

int main() {
    // Two props with the same maps (the two arch controllers), and a third
    // with different ones (a tree).
    LeapColors one, two, tree;
    ColorMap* a1 = one.cycle(6, {2, 3});
    ColorMap* a2 = two.cycle(6, {2, 3});
    tree.solid(8, 0);
    ColorMap* stripes = tree.cycle(16, {4});

    int rainbows = 0;
    const int runs = 2000;
    for (int r = 0; r < runs; r++) {
        // Scene starts a loop (24 min) apart, from 1 December 2026, 4:30 pm.
        uint64_t s = 1796160600ull + (uint64_t)r * 1440;
        one.pick(s * 1000000);
        two.pick(s * 1000000 + 3);  // A few us apart: still the same pick.
        tree.pick(s * 1000000);
        check(one.rainbow() == two.rainbow(), "arches agree on rainbow", s);
        check(one.rainbow() == tree.rainbow(), "tree agrees on rainbow", s);
        check(same(a1, a2, 6), "arches agree on colors", s);
        if (one.rainbow()) {
            rainbows++;
            continue;
        }
        RGB lead = a1->getColor(0);
        check(lead == LeapColors::kPool[0] || lead == LeapColors::kPool[1],
              "led by red or green", s);
        check(!(a1->getColor(0) == a1->getColor(1)), "neighbours differ", s);
        // Arch 6 to arch 1 is a change of color too (2 or 3 colors in 6).
        check(!(a1->getColor(5) == a1->getColor(0)), "wraps round", s);
        for (int i = 0; i < 16; i++) {
            check(stripes->getColor(i) == stripes->getColor((i + 4) % 16),
                  "four stripes in turn, seamless", s);
        }
    }
    printf("%d of %d runs rainbow (expect about %d)\n", rainbows, runs,
           runs / LeapColors::kRainbowOneIn);
    check(rainbows > runs / 5 && rainbows < runs * 3 / 10, "about 1 in 4", 0);
    printf(failures == 0 ? "OK\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
