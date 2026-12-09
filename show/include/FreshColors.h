#pragma once
//
// Wraps a scene's animation so that LeapColors picks fresh colors each time
// the scene starts, before the animation (and the star's, which draws from
// the same LeapColors) draws anything.

#include "Animation.h"
#include "LeapColors.h"

namespace show {

class FreshColors : public Animation {
    LeapColors* colors;
    Animation* inner;

   public:
    FreshColors(Canvas* canvas, LeapColors* colors, Animation* inner)
        : Animation(canvas, nullptr, 0), colors(colors), inner(inner) {}

    int getFPS() override { return inner->getFPS(); }

    void startClock(uint64_t now) override {
        Animation::startClock(now);
        inner->startClock(now);
    }

    void init() override {
        colors->pick(startUs);
        inner->init();
    }

    void setFrameTime(uint64_t now) override {
        Animation::setFrameTime(now);
        inner->setFrameTime(now);
    }

    bool step() override { return inner->step(); }

    void finish() override { inner->finish(); }
};

}  // namespace show
