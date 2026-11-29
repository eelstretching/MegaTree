#ifndef TREE_GREETINGS_H
#define TREE_GREETINGS_H

#pragma once

#include <vector>

#include "Animation.h"
#include "color.h"

/// @brief Greetings for the MegaTree: one line of upright text, tall enough to
/// read from the street, gliding right to left across the strands. The
/// greetings follow one another in a continuous stream. Pacing is by time,
/// so it moves at the same speed whatever the frame rate.
class TreeGreetings : public Animation {
    struct Greeting {
        const char* text;
        RGB color;
        int width;
        int start;
    };
    std::vector<Greeting> greetings;
    int baseX;
    int scale;
    uint32_t usPerStrand;
    int gap;
    int total = 0;

    void draw(const Greeting& g, int y);

   public:
    /// @param baseX where the baseline sits, in pixels up the strands.
    /// @param scale how many pixels up the strand each row of the font takes.
    /// @param usPerStrand how long the text takes to move one strand.
    /// @param gap how many strands of dark between one greeting and the next.
    TreeGreetings(Canvas* canvas, int baseX, int scale, uint32_t usPerStrand,
                  int gap);

    /// @brief Adds a greeting to the end of the stream.
    void add(const char* text, const RGB& color);

    bool step() override;
};

#endif
