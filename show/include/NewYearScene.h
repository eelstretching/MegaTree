#ifndef NEW_YEAR_SCENE_H
#define NEW_YEAR_SCENE_H

#pragma once

// The MegaTree's New Year's Eve countdown, as a show scene. On New Year's Eve
// the show stays on until a quarter past midnight (ShowSchedule.h), and the
// tree leaves the loop for this when the countdown starts (about 10:20 pm:
// it takes one second per pixel off the ground) and plays it until lights
// off. The other props play the loop as usual. The Y command (cmd.py
// newyear) jumps to just before midnight for a dry run.
//
// The parts (newyear::Phase in NewYearArt.h):
//   - The countdown: warm twinkles on the whole tree, and one pixel a second
//     goes dark, from the top of the tree down, so the lit part is the time
//     left. The pixel going out glows warm white as it goes.
//   - The last minute: the whole tree lights again, fast, dense, multicolor
//     twinkles pulsing with each second, and the seconds left big over them.
//   - The last ten seconds: one big digit a second, zooming in.
//   - Midnight: a white flash, then fireworks for the rest of the show, with
//     the new year shimmering gold and white over them for the first minute.
//
// It goes by the show clock (the time each frame is drawn for, in
// microseconds since 1970, UTC), so it's in the right place after a reboot,
// and a dry run is just the clock moved.

#include <stdint.h>

#include "Animation.h"
#include "Fireworks2D.h"
#include "NewYearArt.h"
#include "ShowSchedule.h"
#include "TwinkleFox.h"

namespace show {

/// @brief A canvas that isn't wired to anything: a block of pixels in RAM,
/// for drawing something in street units before it's laid onto the tree.
class MemoryCanvas : public Canvas {
   public:
    MemoryCanvas(uint width, uint height);
    ~MemoryCanvas() override;
    uint getHeight() override { return height; }
    bool set(int x, int y, const RGB& color) override;
    const RGB& get(uint x, uint y) override;
    void fill(const RGB& color) override;

   protected:
    uint height;
    RGB* pixels;
};

class NewYearScene : public Animation {
   public:
    static constexpr int kStrands = 32;
    static constexpr int kHeight = 200;
    /// @brief How tall the fireworks' sky is, in street units (pixel ~171).
    static constexpr int kSkyUnits = 60;

    /// @param canvas the tree: 32 strands of 200, one per row
    /// @param bottoms the first pixel off the ground on each strand
    /// (TreeBottoms.h)
    NewYearScene(Canvas* canvas, const uint16_t* bottoms);

    /// @brief Says which midnight to count down to, in microseconds since
    /// 1970 (UTC), and the year that starts then.
    void setMidnight(int64_t midnightUs, int year);

    /// @brief How long the countdown takes: one second per pixel off the
    /// ground.
    int64_t countdownUs() const {
        return (int64_t)countdown.total() * 1000000;
    }

    /// @brief Seconds to midnight on this scene's clock (negative after).
    double secondsLeft() const;

    newyear::Phase phase() const { return current; }

    /// @brief Stepped once a frame; goes by the clock.
    int getFPS() override { return 0; }

    void init() override;
    bool step() override;

   protected:
    newyear::Countdown<kStrands, kHeight> countdown;
    newyear::Street<kStrands, kHeight> street;
    TwinkleFox calm;
    TwinkleFox frantic;
    MemoryCanvas sky;
    Fireworks2D fireworks;

    int64_t midnightUs = 0;
    int year = 0;
    newyear::Phase current = newyear::BEFORE;

    /// @brief Microseconds owed to the fireworks, which step at a fixed rate.
    uint32_t fireworksOwedUs = 0;

    /// @brief Steps a fixed-rate animation as often as it's owed.
    static void stepAt(Animation& a, int fps, uint32_t& owedUs,
                       uint32_t frameUs);

    void darkenGround();
    void drawCountdown(double s);
    void drawFinalMinute(double s);
    void drawFinalTen(double s);
    void drawCelebration(double s);
    /// @brief Lays the fireworks' sky onto the tree.
    void drawSky();
    /// @brief Draws digits over the tree in a color, alpha out of 255.
    void drawDigits(const char* text, float height, const RGB& color,
                    int alpha);
};

}  // namespace show

#endif
