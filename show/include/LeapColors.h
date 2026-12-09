#ifndef LEAP_COLORS_H
#define LEAP_COLORS_H

#pragma once

#include <stdint.h>

#include <initializer_list>
#include <vector>

#include "ArrayColorMap.h"
#include "color.h"

namespace show {

class ShowDirector;

/// @brief Fresh colors for the Leap scenes each time they play, the way last
/// year's tree's RotRandRows and RotRandColumns picked theirs: a few
/// different colors at random, but only from a short list of Christmas ones
/// (red, green, white, gold and ice blue), and always led by red or green.
/// Now and then (one run in kRainbowOneIn) the whole scene goes rainbow
/// instead.
///
/// The pick comes from the moment the scene started, not from the Pico's
/// random number generator, so every prop makes the same one: both groups of
/// arches agree on the ball's colors, and when Leap goes rainbow it goes
/// rainbow on every prop at once. A prop that reboots mid-scene picks the
/// same again.
///
/// The animations draw from color maps that this owns and fills in afresh at
/// each pick (see cycle() and solid()), through indices 0, 1, 2, ... into
/// them, so they don't need to know about any of this. Wrap the scene's
/// animation in a FreshColors (or the arches' in a FreshArchColors) to pick
/// when the scene starts.
class LeapColors {
   public:
    /// @brief One run in this many is a rainbow.
    static constexpr int kRainbowOneIn = 4;

    /// @param director for the W command, which forces a rainbow
    explicit LeapColors(ShowDirector* director = nullptr)
        : director(director) {}
    ~LeapColors();

    LeapColors(const LeapColors&) = delete;
    LeapColors& operator=(const LeapColors&) = delete;

    /// @brief A color map of slots colors for an animation that takes its
    /// colors in turn, like stripes or arches: index i gets the i % n th
    /// picked Christmas color, where n is one of counts (picked at random
    /// each run), or in a rainbow run, the colors of the rainbow spread
    /// evenly over all the slots.
    ///
    /// Pick slots so the pattern wraps round seamlessly both ways: a count
    /// of stripes or bands that covers the canvas exactly once, and that
    /// every one of counts divides.
    ColorMap* cycle(uint8_t slots, std::initializer_list<uint8_t> counts);

    /// @brief A color map of slots colors that are all the which th picked
    /// Christmas color, or in a rainbow run, the rainbow spread over the
    /// slots, starting half way round for which 1 (so two spirals don't
    /// match).
    ColorMap* solid(uint8_t slots, uint8_t which);

    /// @brief Picks the colors for a run of the scene that started at
    /// startUs, and fills in every map.
    void pick(uint64_t startUs);

    /// @brief Whether the latest pick is a rainbow.
    bool rainbow() const { return isRainbow; }

    /// @brief The Christmas colors to choose from, the first two (red and
    /// green) the ones that can lead.
    static constexpr int kPoolSize = 5;
    static const RGB kPool[kPoolSize];
    static const char* const kPoolNames[kPoolSize];

   private:
    struct Map {
        ArrayColorMap* map;
        uint8_t slots;
        bool solid;
        uint8_t which;
        std::vector<uint8_t> counts;
    };
    ShowDirector* director;
    std::vector<Map> maps;
    bool isRainbow = false;

    ArrayColorMap* add(uint8_t slots, bool solid, uint8_t which,
                       std::initializer_list<uint8_t> counts);
};

}  // namespace show

#endif
