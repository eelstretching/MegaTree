#ifndef MENORAH_H
#define MENORAH_H

#pragma once

#include "Animation.h"
#include "color.h"

/// @brief A Hanukkah menorah on the MegaTree: a gold stand with eight candles
/// and the raised shamash in the middle, on every third strand across the
/// lower half of the tree. The shamash lights first, then the night's
/// candles one by one, newest (left most, from the street) first, and then
/// the flames just flicker gently. Paced by time.
///
/// Candles go into the menorah from the right and are lit from the left, so
/// on night n the n right most candles burn.
class Menorah : public Animation {
    int night = 1;

    void drawStand();
    void drawFlame(int strand, int tipX, int seed, int64_t litUs);

   public:
    explicit Menorah(Canvas* canvas) : Animation(canvas, nullptr) {}

    /// @brief How many candles to light, 1 to 8, not counting the shamash
    /// (which is always lit).
    void setNight(int n) { night = n < 1 ? 1 : (n > 8 ? 8 : n); }
    int getNight() const { return night; }

    bool step() override;
};

#endif
