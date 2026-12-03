#include "CitgoScene.h"

#include "Canvas.h"

void CitgoScene::startClock(uint64_t now) {
    Animation::startClock(now);
    background->startClock(now);
}

void CitgoScene::setFrameTime(uint64_t now) {
    Animation::setFrameTime(now);
    background->setFrameTime(now);
}

bool CitgoScene::step() {
    aw.start();
    background->step();
    Canvas* c = canvas;
    sign.draw((int64_t)elapsedUs(), [c](int x, int y, citgo::Color color) {
        c->set(x, y, RGB(color.r, color.g, color.b));
    });
    aw.finish();
    return true;
}
