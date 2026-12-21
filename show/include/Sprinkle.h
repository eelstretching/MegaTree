#ifndef SPRINKLE_H
#define SPRINKLE_H

#pragma once

#include "Animation.h"

/// @brief A sprinkling of glints in one color over another animation: now and
/// then a pixel slowly brightens to the color and fades back to whatever the
/// animation underneath is showing, the same slow rise and fall as
/// Starlight's glints (about 0.8 s up and 1.6 s down).
///
/// In the show it puts a few purple twinkles into Hearth on both trees
/// (Lisa's favorite color, Jacob's idea, 2026-12-02).
///
/// Like SantaFlight, it steps the animation it wraps first and then draws
/// over the canvas, so it can wrap anything, and SantaFlight can wrap it.
class Sprinkle : public Animation {
   public:
    /// @brief The most glints that can be lit at once; with a glint lasting
    /// about 2.4 s that's room for more than 10 a second.
    static const int kMaxGlints = 32;

   protected:
    Animation* background;
    RGB color;
    uint glintsPerSecond;

    struct Glint {
        uint32_t pixel;
        /// @brief How far through its rise and fall, 0 for a free slot.
        uint8_t phase;
    };
    Glint glints[kMaxGlints];

    /// @brief Glints due but not started yet.
    uint owed = 0;
    /// @brief Leftover fractions of what was due last frame, in millionths.
    uint32_t glintCarry = 0;
    uint32_t phaseCarry = 0;

   public:
    /// @param canvas the canvas to draw on
    /// @param background what to sprinkle over; it's stepped every frame
    /// @param color the color of the glints at their brightest
    /// @param glintsPerSecond how many glints start each second across the
    /// whole canvas
    Sprinkle(Canvas* canvas, Animation* background, const RGB& color,
             uint glintsPerSecond);

    /// @brief How many glints start each second; 0 for none. Glints lit
    /// already finish.
    void setGlintsPerSecond(uint n) { glintsPerSecond = n; }
    uint getGlintsPerSecond() { return glintsPerSecond; }

    int getFPS() override { return 0; }
    void init() override;
    void startClock(uint64_t now) override;
    void setFrameTime(uint64_t now) override;
    bool step() override;
    void finish() override { background->finish(); }
};

#endif
