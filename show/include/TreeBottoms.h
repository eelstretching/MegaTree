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
// Count them from the house with show/ruler.py (or R n over serial) once the
// ring is where it's staying. Zeros until then: every strand starts at the
// ground.
static constexpr int kTreeStrands = 32;
static constexpr uint16_t kTreeBottom[kTreeStrands] = {
    0, 0, 0, 0, 0, 0, 0, 0,   // strands 1-8
    0, 0, 0, 0, 0, 0, 0, 0,   // strands 9-16
    0, 0, 0, 0, 0, 0, 0, 0,   // strands 17-24
    0, 0, 0, 0, 0, 0, 0, 0,   // strands 25-32
};
