#include "SantaFaceScene.h"

#include "Canvas.h"

santaface::Face<32, 200> SantaFaceScene::face;

void SantaFaceScene::startClock(uint64_t now) {
    Animation::startClock(now);
    background->startClock(now);
}

void SantaFaceScene::setFrameTime(uint64_t now) {
    Animation::setFrameTime(now);
    background->setFrameTime(now);
}

bool SantaFaceScene::step() {
    aw.start();
    background->step();
    Canvas* c = canvas;
    face.draw((int64_t)elapsedUs(), [c](int x, int y, santaface::Color color) {
        c->set(x, y, RGB(color.r, color.g, color.b));
    });
    aw.finish();
    return true;
}
