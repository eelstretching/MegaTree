#ifndef SWEEPING_BANDS_H
#define SWEEPING_BANDS_H

#pragma once

#include <stdint.h>

#include <vector>

#include "Animation.h"
#include "BandColors.h"

/// @brief Broad bands of color that wind round a tree and slowly turn, for
/// the Swirl scene.
///
/// Each band is a helix: from the bottom of the tree to the top it moves a
/// set number of band widths round, more and more as it climbs, so on a cone
/// it reads from the street as a long sweeping curve. How far it winds sways
/// slowly back and forth, so the curves bend a little as they turn. Band
/// edges are soft (worked out to a fraction of a pixel, then blended), so
/// the bands glide smoothly from strand to strand instead of stepping. The
/// colors, and how many of them, come from a BandColors.
///
/// Everything goes by the clock (getFPS() is 0), so it's in the same place on
/// every prop and after a reboot.
///
/// The canvas is a tree's: one row per strand (or column), x up from the
/// bottom, row 0 on the left from the street.
class SweepingBands : public Animation {
   public:
    /// @brief The look of the bands. The defaults are the MegaTree's.
    struct Shape {
        /// @brief How many bands fit across the strands, all colors counted
        /// (4 on the MegaTree is two red and two white).
        float bands = 4;
        /// @brief How many band widths each band moves sideways from the
        /// bottom of the tree to the top.
        float twist = 1.6f;
        /// @brief How the twist builds up the tree: 1 winds evenly; more than
        /// 1 keeps the bands upright near the bottom and sweeps them round
        /// harder toward the top, which reads as a curve.
        float curve = 1.6f;
        /// @brief How much the twist sways either way, as a fraction of it.
        float sway = 0.3f;
        /// @brief How long one sway, there and back, takes.
        float swaySeconds = 40;
        /// @brief How long a band takes to move its own width round the tree,
        /// left to right from the street. Negative turns them the other way.
        float secondsPerBand = 4;
    };

    /// @param canvas the tree
    /// @param colors the band colors (not copied: keep it around)
    /// @param shape how the bands look and move
    SweepingBands(Canvas* canvas, BandColors* colors, const Shape& shape);

    void init() override;
    bool step() override;
    int getFPS() override { return 0; }

   private:
    BandColors* colors;
    Shape shape;

    /// @brief This frame's phase for each strand and for each pixel up the
    /// strand.
    std::vector<uint32_t> strandPhase;
    std::vector<uint32_t> twistPhase;
};

#endif
