#ifndef BULBCHASE_H
#define BULBCHASE_H

#pragma once

#include <vector>

#include "Animation.h"

/// @brief How a BulbChase moves.
enum class ChaseMode {
    /// @brief A repeating run of colors steps along the string, one bulb at
    /// a time: red red green green crawling along, a candy cane, or a theater
    /// marquee if some of the colors are black (dark bulbs). Two colors
    /// crawling one bulb at a time is the old "alternate flash".
    CRAWL,
    /// @brief The string fills with each color in turn, bulb by bulb from
    /// the controller end, rests full for a moment, and the next color fills
    /// over it.
    WIPE,
};

/// @brief The chases of an old-fashioned string of Christmas bulbs, stepping
/// a bulb at a time like a mechanical flasher, not sliding smoothly.
///
/// Each step, a bulb that changes color fades over the first part of the
/// step (setSoftness), the old color dimming out as the new one glows up the
/// way a filament does, then holds; with no softness the steps are crisp.
/// Like ClassicLights, each bulb is a little brighter or dimmer than its
/// neighbours and a dimming bulb reddens. It goes by the clock (fps 0), so it
/// looks the same at any frame rate, and it draws every pixel every step, so
/// CrossFade can fade it in.
///
/// Bulb n is pixel n along each row of the canvas.
class BulbChase : public Animation {
   protected:
    std::vector<RGB> colors;
    ChaseMode mode;
    uint32_t stepMs;
    /// @brief How much of each step a changing bulb takes to change, out of
    /// 255.
    uint8_t softness = 64;
    /// @brief WIPE: how many steps the string rests full before the next
    /// color.
    uint32_t holdSteps = 20;
    /// @brief Run toward the controller instead of away from it.
    bool reverse = false;

    /// @brief Bulb n's color index, steps steps in, in CRAWL.
    int crawlColor(int n, int64_t steps);

   public:
    /// @param canvas the canvas to draw on
    /// @param colors the colors in order along the string (CRAWL) or one
    /// after the other (WIPE); RGB::Black is a dark bulb
    /// @param mode crawl or wipe
    /// @param stepMs how long between steps; 0 holds still (CRAWL)
    BulbChase(Canvas* canvas, const std::vector<RGB>& colors,
              ChaseMode mode = ChaseMode::CRAWL, uint32_t stepMs = 500);

    /// @brief How much of each step a changing bulb takes to change: 0 for
    /// a crisp switch, 255 to fade the whole step through. Default 64.
    void setSoftness(uint8_t s) { softness = s; }

    /// @brief WIPE: how many steps the string rests full of one color
    /// before the next fills over it. Default 20.
    void setHoldSteps(uint32_t s) { holdSteps = s; }

    /// @brief Run toward the controller end instead of away from it.
    void setReverse(bool r) { reverse = r; }

    bool step() override;
};

#endif
