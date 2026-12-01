#include "SantaFlight.h"

#include "colorutils.h"

SantaFlight::SantaFlight(Canvas* canvas, Animation* background,
                         int64_t firstUs, int64_t everyUs,
                         const santa::FlightShape& shape)
    : Animation(canvas, nullptr, 0),
      background(background),
      flight(shape),
      firstUs(firstUs),
      everyUs(everyUs) {}

void SantaFlight::init() {
    //
    // A flight asked for just before the scene (re)started still happens:
    // flyPending is left alone.
    askedAtUs = -1;
    background->init();
}

void SantaFlight::startClock(uint64_t now) {
    Animation::startClock(now);
    background->startClock(now);
}

void SantaFlight::setFrameTime(uint64_t now) {
    Animation::setFrameTime(now);
    background->setFrameTime(now);
}

int64_t SantaFlight::intoFlight(int64_t t) const {
    int64_t d = flight.durationUs();
    if (askedAtUs >= 0 && t - askedAtUs < d) {
        return t - askedAtUs;
    }
    if (firstUs < 0 || t < firstUs) {
        return -1;
    }
    int64_t since = t - firstUs;
    if (everyUs > 0) {
        since %= everyUs;
    }
    return since < d ? since : -1;
}

bool SantaFlight::step() {
    aw.start();
    background->step();
    int64_t t = (int64_t)elapsedUs();
    if (flyPending) {
        flyPending = false;
        askedAtUs = t;
    }
    int64_t f = intoFlight(t);
    if (f >= 0) {
        uint8_t level = flight.backgroundLevel(f);
        if (level < 255) {
            int w = canvas->getWidth();
            int h = canvas->getHeight();
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    canvas->set(x, y, canvas->get(x, y).scale8(level));
                }
            }
        }
        Canvas* c = canvas;
        flight.draw(f, [c](int x, int y, santa::Color color, uint8_t a) {
            c->set(x, y, blend(c->get(x, y), RGB(color.r, color.g, color.b), a));
        });
    }
    aw.finish();
    return true;
}
