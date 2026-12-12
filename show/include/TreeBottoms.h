#pragma once

#include <stdint.h>

// Where each MegaTree strand comes up off the lawn. All the strands hang from
// the topper, so pixel N is at the same height on every strand, but the lawn
// slopes down from left to right, so the left strands have more of their
// first pixels lying on the ground.
//
// kTreeBottom[i] is the first pixel of strand i + 1 (counting from the left,
// as the street sees it; canvas row i) that's off the ground, counted from the
// start of the strand at the bottom. Scenes that want a "floor", like the
// Icicles' splashes, use it.
//
// Counted by Steve with show/ruler.py on 2026-12-12, after the ring was
// narrowed: the number of pixels lying on the ground, which is also the
// (0-based) index of the first one off it. Count again if the ring moves.
static constexpr int kTreeStrands = 32;
static constexpr uint16_t kTreeBottom[kTreeStrands] = {
    15, 15, 15, 15, 15, 15, 15, 15,  // strands 1-8
    15, 15, 15, 15, 16, 15, 14, 14,  // strands 9-16
    15, 15, 11, 10, 11, 10,  9,  8,  // strands 17-24
     7,  9,  7,  7,  7,  7,  6,  8,  // strands 25-32
};
