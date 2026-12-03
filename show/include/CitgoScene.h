#ifndef CITGO_SCENE_H
#define CITGO_SCENE_H

#pragma once

#include "Animation.h"
#include "CitgoSign.h"

/// @brief Boston's Citgo sign on the MegaTree, over another animation (a
/// green TwinkleFox, in the show): the white panel with the red neon triangle
/// and blue CITGO letters, the neon lighting up and going dark like the real
/// sign's. See CitgoSign.h.
class CitgoScene : public Animation {
    Animation* background;
    citgo::Sign<32, 200> sign;

   public:
    /// @param canvas the tree, 200 pixels up and 32 strands across
    /// @param background what shows round the sign; it's stepped every frame
    CitgoScene(Canvas* canvas, Animation* background)
        : Animation(canvas, nullptr, 0), background(background) {}

    int getFPS() override { return 0; }
    void init() override { background->init(); }
    void startClock(uint64_t now) override;
    void setFrameTime(uint64_t now) override;
    bool step() override;
    void finish() override { background->finish(); }
};

#endif
