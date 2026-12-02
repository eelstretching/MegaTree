#pragma once
//
// Two animations sharing one scene: the first for `seconds`, then the second
// for `seconds`, and round again. Each one starts afresh (init) on a clean
// canvas when its turn comes. Turns go by the scene's clock, so every prop
// showing the scene switches at the same moment.

#include "Animation.h"

namespace show {

class TakeTurns : public Animation {
    Animation* turns[2];
    uint64_t usPerTurn;
    int which = -1;

    Animation* current() { return turns[which < 0 ? 0 : which]; }

    void begin(int w) {
        which = w;
        canvas->clear();
        turns[w]->startClock(nowUs);
        turns[w]->init();
    }

   public:
    TakeTurns(Canvas* canvas, Animation* first, Animation* second,
              uint32_t seconds)
        : Animation(canvas, nullptr, 0),
          turns{first, second},
          usPerTurn((uint64_t)seconds * 1000000) {}

    int getFPS() override { return current()->getFPS(); }

    void startClock(uint64_t now) override {
        Animation::startClock(now);
        which = -1;
    }

    void init() override { begin(0); }

    void setFrameTime(uint64_t now) override {
        Animation::setFrameTime(now);
        current()->setFrameTime(now);
    }

    bool step() override {
        int due = (int)((elapsedUs() / usPerTurn) % 2);
        if (due != which) {
            current()->finish();
            begin(due);
        }
        if (!current()->step()) {
            current()->finish();
            begin(which);
        }
        return true;
    }

    void finish() override { current()->finish(); }
};

}  // namespace show
