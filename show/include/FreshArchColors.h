#pragma once
//
// FreshColors for the arches: wraps a scene's archimation so that LeapColors
// picks fresh colors each time the scene starts.

#include "Archimation.h"
#include "LeapColors.h"

namespace show {

class FreshArchColors : public Archimation {
    LeapColors* colors;
    Archimation* inner;

   public:
    FreshArchColors(ArchSet* arches, LeapColors* colors, Archimation* inner)
        : Archimation(arches, nullptr, 0), colors(colors), inner(inner) {}

    int getFPS() override { return inner->getFPS(); }

    void startClock(uint64_t now) override {
        Archimation::startClock(now);
        inner->startClock(now);
    }

    void init() override {
        colors->pick(startUs);
        inner->init();
    }

    void setFrameTime(uint64_t now) override {
        Archimation::setFrameTime(now);
        inner->setFrameTime(now);
    }

    bool step() override { return inner->step(); }

    void finish() override { inner->finish(); }
};

}  // namespace show
