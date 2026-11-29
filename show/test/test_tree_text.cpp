// Checks that tree text comes out upright and reads left to right from the
// street. Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -Ishow/include -I../PicoLEDs/include
//       show/test/test_tree_text.cpp -o /tmp/test_tree_text
//   /tmp/test_tree_text
//
// It prints the canvas as the street sees it: up is up, strand 1 on the left.
#include <stdio.h>
#include <string.h>

#include "6x10_font.h"
#include "TreeText.h"

static const int STRANDS = 32;
static const int HEIGHT = 200;
static char tree[HEIGHT][STRANDS];
static int failures = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                              \
        }                                                            \
    } while (0)

static void clear() { memset(tree, '.', sizeof(tree)); }

static void draw(const char* text, int y, int x, int scale) {
    treetext::draw(font_6x10, text, y, x, scale, [](int px, int py) {
        if (px >= 0 && px < HEIGHT && py >= 0 && py < STRANDS) {
            tree[px][py] = '#';
        }
    });
}

static void print(int lo, int hi) {
    for (int x = hi; x >= lo; x--) {
        printf("%3d %.*s\n", x, STRANDS, tree[x]);
    }
}

int main() {
    // "LT" at strand 0, baseline 70, scale 1: L's upright stroke is on the
    // left (strand 0) and its foot is at the bottom (the baseline).
    clear();
    draw("LT", 0, 70, 1);
    print(68, 78);
    CHECK(tree[76][0] == '#');  // top of the L's upright
    CHECK(tree[70][0] == '#');  // the L's foot, at the baseline
    CHECK(tree[70][4] == '#');  // ...which runs right
    CHECK(tree[76][4] == '.');  // and the L has nothing top right
    CHECK(tree[76][6] == '#');  // T's bar is at the top, in the next cell
    CHECK(tree[70][8] == '#');  // and its stem reaches the baseline

    // Scale 4 stretches it up the strands: 7 rows of capital, 28 pixels.
    clear();
    draw("MERRY", 1, 64, 4);
    print(60, 95);
    CHECK(tree[64][1] == '#');
    CHECK(tree[91][1] == '#');
    CHECK(tree[92][1] == '.');
    CHECK(tree[63][1] == '.');

    CHECK(treetext::width(font_6x10, "MERRY CHRISTMAS") == 90);

    if (failures == 0) {
        printf("All tree text checks passed.\n");
    }
    return failures == 0 ? 0 : 1;
}
