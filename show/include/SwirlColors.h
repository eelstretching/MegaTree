#ifndef SWIRL_COLORS_H
#define SWIRL_COLORS_H

#pragma once

#include "BandColors.h"

namespace show {

/// @brief The Swirl scene's band colors, for every prop. Change them here and
/// rebuild every prop so they all agree.
///
/// Each set is any number of colors, two or more, that the bands take in
/// turn; the sets play one after another, kSwirlSecondsPerSet each, easing
/// into each other over kSwirlBlendSeconds. Easing only works between sets
/// with the same number of colors; otherwise they change at the cut.
/// The scene is 4 minutes, so two sets of 2 minutes fit it exactly. For
/// three colors, try {RGB::Red, RGB::Green, RGB::White}.
constexpr float kSwirlSecondsPerSet = 120;
constexpr float kSwirlBlendSeconds = 4;
/// @brief How soft the band edges are (0 hard to 1 all blend), and the
/// darker seam between bands (so red and green meet in a dark line rather
/// than a muddy yellow).
constexpr float kSwirlSoftness = 0.3f;
constexpr float kSwirlSeam = 0.1f;

inline void addSwirlColors(BandColors& colors) {
    colors.add({RGB::Red, RGB::White});
    colors.add({RGB::Red, RGB::Green});
}

/// @brief A BandColors with the Swirl scene's colors and timing.
struct SwirlColors : BandColors {
    SwirlColors()
        : BandColors(kSwirlSecondsPerSet, kSwirlBlendSeconds, kSwirlSoftness,
                     kSwirlSeam) {
        addSwirlColors(*this);
    }
};

}  // namespace show

#endif
