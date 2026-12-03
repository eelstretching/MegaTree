#include "Sprinkle.h"

#include "colorutils.h"
#include "math8.h"

/// @brief How far a glint moves through its 256-step rise and fall each
/// second, the same as Starlight's.
#define GLINT_SPEED 90

/// @brief How much of something moving at ratePerSecond is due in frameUs
/// microseconds, carrying the fraction over to the next frame.
static uint32_t due(uint32_t ratePerSecond, uint32_t frameUs, uint32_t& carry) {
    uint64_t total = (uint64_t)ratePerSecond * frameUs + carry;
    carry = (uint32_t)(total % 1000000);
    return (uint32_t)(total / 1000000);
}

/// @brief Slow at 0 and 255, fastest in the middle.
static uint8_t easeInOut(uint8_t i) {
    uint8_t j = i < 128 ? i : 255 - i;
    uint8_t e = scale8(j, j) * 2;
    return i < 128 ? e : 255 - e;
}

/// @brief A gentle rise over the first third and a slower fall over the rest.
static uint8_t glintBrightness(uint8_t phase) {
    if (phase < 86) {
        return easeInOut(phase * 3);
    }
    uint8_t fall = (phase - 86) + ((phase - 86) >> 1);
    return easeInOut(255 - fall);
}

Sprinkle::Sprinkle(Canvas* canvas, Animation* background, const RGB& color,
                   uint glintsPerSecond)
    : Animation(canvas, nullptr, 0),
      background(background),
      color(color),
      glintsPerSecond(glintsPerSecond) {
    for (Glint& g : glints) {
        g.pixel = 0;
        g.phase = 0;
    }
}

void Sprinkle::init() {
    for (Glint& g : glints) {
        g.phase = 0;
    }
    owed = 0;
    glintCarry = 0;
    phaseCarry = 0;
    background->init();
}

void Sprinkle::startClock(uint64_t now) {
    Animation::startClock(now);
    background->startClock(now);
}

void Sprinkle::setFrameTime(uint64_t now) {
    Animation::setFrameTime(now);
    background->setFrameTime(now);
}

bool Sprinkle::step() {
    aw.start();
    background->step();
    int w = canvas->getWidth();
    int h = canvas->getHeight();
    uint32_t pixels = (uint32_t)(w * h);

    //
    // Start the glints that are due in free slots; if they're all lit, the
    // extra ones just don't happen.
    owed += due(glintsPerSecond, getFrameUs(), glintCarry);
    for (Glint& g : glints) {
        if (owed == 0) {
            break;
        }
        if (g.phase == 0) {
            g.pixel = random16(pixels);
            g.phase = 1;
            owed--;
        }
    }
    owed = 0;

    uint32_t glintStep = due(GLINT_SPEED, getFrameUs(), phaseCarry);
    for (Glint& g : glints) {
        if (g.phase == 0) {
            continue;
        }
        int x = g.pixel % w;
        int y = g.pixel / w;
        canvas->set(x, y, blend(canvas->get(x, y), color,
                                glintBrightness(g.phase)));
        g.phase = g.phase + glintStep > 255 ? 0 : g.phase + glintStep;
    }
    aw.finish();
    return true;
}
