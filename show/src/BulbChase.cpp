#include "BulbChase.h"

#include "ClassicLights.h"
#include "math8.h"

/// @brief Slow at 0 and 255, fastest in the middle.
static uint8_t easeInOut(uint8_t i) {
    uint8_t j = i < 128 ? i : 255 - i;
    uint8_t e = scale8(j, j) * 2;
    return i < 128 ? e : 255 - e;
}

/// @brief A bulb changing from one color to another, t of the way (0-255):
/// the old one dims out over the first two thirds as the new one glows up
/// over the last two, both like filaments, so red to green dips dim halfway
/// rather than flashing yellow.
static RGB change(const RGB& from, const RGB& to, uint8_t t) {
    if (from == to) {
        return to;
    }
    uint32_t out = (uint32_t)t * 3 / 2;
    uint32_t in = t > 85 ? (uint32_t)(t - 85) * 3 / 2 : 0;
    RGB c = ClassicLights::dimBulb(from, 255 - (out > 255 ? 255 : out));
    c += ClassicLights::dimBulb(to, in > 255 ? 255 : in);
    return c;
}

BulbChase::BulbChase(Canvas* canvas, const std::vector<RGB>& colors,
                     ChaseMode mode, uint32_t stepMs)
    : Animation(canvas, nullptr, 0),
      colors(colors),
      mode(mode),
      stepMs(stepMs) {
    if (this->colors.empty()) {
        this->colors.push_back(ClassicLights::WarmWhite);
    }
}

int BulbChase::crawlColor(int n, int64_t steps) {
    int64_t k = (int64_t)colors.size();
    int64_t i = reverse ? n + steps : n - steps;
    return (int)(((i % k) + k) % k);
}

bool BulbChase::step() {
    aw.start();
    int w = canvas->getWidth();
    int h = canvas->getHeight();
    uint64_t stepUs = (uint64_t)stepMs * 1000;
    int64_t steps = 0;
    uint8_t into = 255;  // how far through the current step, 0-255
    if (stepUs > 0) {
        steps = (int64_t)(elapsedUs() / stepUs);
        into = (uint8_t)((elapsedUs() % stepUs) * 256 / stepUs);
    }
    //
    // How far a changing bulb has got.
    uint8_t t = 255;
    if (softness > 0 && into < softness) {
        t = easeInOut((uint8_t)((uint32_t)into * 255 / softness));
    }

    //
    // WIPE: which fill, and how far along it the leading bulb is.
    int k = (int)colors.size();
    int64_t perFill = (int64_t)w + holdSteps;
    int fill = (int)((steps / perFill) % k);
    int before = (fill + k - 1) % k;
    int64_t lead = steps % perFill;

    //
    // Each bulb's own brightness, 78% to 100%, as ClassicLights does it.
    uint16_t prng16 = 4242;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            prng16 = (uint16_t)(prng16 * 2053) + 1384;
            uint8_t own = 200 + ((prng16 >> 8) % 56);
            RGB c;
            if (mode == ChaseMode::CRAWL) {
                c = change(colors[crawlColor(x, steps - 1)],
                           colors[crawlColor(x, steps)], t);
            } else {
                //
                // Bulbs counted from the end the fill starts at.
                int n = reverse ? w - 1 - x : x;
                if (n < lead) {
                    c = colors[fill];
                } else if (n == lead) {
                    c = change(colors[before], colors[fill], t);
                } else {
                    c = colors[before];
                }
            }
            canvas->set(x, y, ClassicLights::dimBulb(c, own));
        }
    }
    aw.finish();
    return true;
}
