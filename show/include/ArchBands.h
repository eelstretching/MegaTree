#ifndef ARCH_BANDS_H
#define ARCH_BANDS_H

#pragma once

#include "Archimation.h"
#include "BandColors.h"

/// @brief The arches' part of the Swirl scene: soft-edged bands in the same
/// colors as the trees' SweepingBands, climbing both legs of every arch
/// together and meeting at the apex, each arch a little behind its
/// left-hand neighbour so the bands roll along the row as a slow wave.
///
/// It goes by the clock and counts arches across the whole show
/// (ArchSet::setShowPlace()), so the wave carries on across controllers.
class ArchBands : public Archimation {
    BandColors* colors;
    float pixelsPerBand;
    float secondsPerBand;
    float lagBands;

   public:
    /// @param arches the arches to draw on
    /// @param colors the band colors (not copied: keep it around)
    /// @param pixelsPerBand how wide a band is, in pixels up a leg
    /// @param secondsPerBand how long a band takes to climb its own width
    /// @param lagBands how far behind its left-hand neighbour each arch is,
    /// in band widths
    ArchBands(ArchSet* arches, BandColors* colors, float pixelsPerBand,
              float secondsPerBand, float lagBands);

    bool step() override;
};

#endif
