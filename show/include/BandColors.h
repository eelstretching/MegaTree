#ifndef BAND_COLORS_H
#define BAND_COLORS_H

#pragma once

#include <stdint.h>

#include <initializer_list>
#include <vector>

#include "color.h"

/// @brief The colors for the Swirl scene's bands, shared by the trees'
/// SweepingBands and the arches' ArchBands, so every prop plays the same
/// colors and changes them at the same moment.
///
/// A color set is any number of colors, two or more, that the bands take in
/// turn: {red, white} makes candy cane stripes, {red, green, white} goes
/// red, green, white, red, green, white... It can play several sets one
/// after another, easing from one to the next. Sets with different numbers
/// of colors can't ease into each other, so they change at the cut instead
/// (best to keep the sets in one BandColors the same size).
///
/// Positions are 32 bit fractions of one cycle (one band of each color in
/// turn), so 2^32 is a whole cycle and they wrap round for free. Edges
/// between bands are soft, and there can be a darker seam between them.
class BandColors {
   public:
    /// @param secondsPerSet how long each color set plays before easing into
    /// the next
    /// @param blendSeconds how long the easing from one set to the next takes
    /// @param softness the share of each band that blends into its
    /// neighbours, from 0 (hard edges) to 1 (all blend)
    /// @param seam a darker seam between bands, as a share of each band, so
    /// colors that would blend to mud (red and green) meet in a soft dark
    /// line instead. 0 for none.
    BandColors(float secondsPerSet, float blendSeconds, float softness,
               float seam);

    /// @brief Adds a color set, two colors or more, to the end of the list.
    void add(std::initializer_list<RGB> colors);
    void add(const std::vector<RGB>& colors);

    bool empty() const { return sets.empty(); }

    /// @brief How many colors (so bands per cycle) are playing now.
    int count() const { return (int)now.size(); }

    /// @brief Works out the colors usIntoScene into the scene, easing between
    /// sets. Call once a frame, before mix().
    void update(uint64_t usIntoScene);

    /// @brief The color at a point phase of the way through a cycle of bands.
    RGB mix(uint32_t phase) const;

    /// @brief A number of cycles (any size, either sign) as a phase.
    static uint32_t toPhase(double cycles);

    /// @brief How far a pattern that moves one cycle every usPerCycle has got
    /// after us microseconds, as a phase. Exact however long it runs.
    static uint32_t travel(uint64_t us, uint64_t usPerCycle);

   private:
    std::vector<std::vector<RGB>> sets;
    std::vector<RGB> now;
    uint64_t usPerSet;
    uint64_t blendUs;

    static constexpr int kTableBits = 8;
    /// @brief How much a band shows, out of 255, at each point across a band:
    /// in the band itself, and in the band before and after it (its soft
    /// edges spilling over).
    uint8_t own[1 << kTableBits];
    uint8_t before[1 << kTableBits];
    uint8_t after[1 << kTableBits];
};

#endif
