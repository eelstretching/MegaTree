#include "NewYearScene.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "HolidayPalettes.h"
#include "ShowLog.h"

namespace show {

MemoryCanvas::MemoryCanvas(uint width, uint height)
    : Canvas(width), height(height), pixels(new RGB[width * height]) {
    fill(RGB::Black);
}

MemoryCanvas::~MemoryCanvas() { delete[] pixels; }

bool MemoryCanvas::set(int x, int y, const RGB& color) {
    if (x < 0 || y < 0 || x >= (int)width || y >= (int)height) {
        return false;
    }
    pixels[y * width + x] = color;
    return true;
}

const RGB& MemoryCanvas::get(uint x, uint y) {
    static const RGB black(0, 0, 0);
    if (x >= width || y >= height) {
        return black;
    }
    return pixels[y * width + x];
}

void MemoryCanvas::fill(const RGB& color) {
    for (uint i = 0; i < width * height; i++) {
        pixels[i] = color;
    }
}

// The countdown's twinkles: warm white and gold, like the Hearth glow.
static const RGB kFairy(0xFFE42D);
static const RGB kGoldTwinkle(0xD5B534);
static const RGB kWarmWhite(0xFFF0D0);
static const RGBPalette16 kWarmPalette(
    kFairy, kFairy, kFairy, kFairy, kFairy, kFairy, kFairy, kFairy,
    kGoldTwinkle, kGoldTwinkle, kGoldTwinkle, kGoldTwinkle,
    kWarmWhite, kWarmWhite, kWarmWhite, kWarmWhite);

// The last ten seconds' digits, one color each in turn.
static const RGB kDigitColors[] = {
    RGB(255, 200, 40),   // gold
    RGB(255, 20, 20),    // red
    RGB(28, 191, 38),    // green
    RGB(255, 252, 245),  // warm white
    RGB(40, 80, 255),    // blue
};

static const RGB kGold(255, 190, 30);
static const RGB kGlow(255, 228, 45);  // fairy light

// The fireworks' physics moves a fixed amount a step, at this many steps a
// second. (The twinkles go by the clock, so they're drawn fresh every frame:
// the dimming and digits drawn over them each frame mustn't pile up.)
static constexpr int kFireworksFps = 30;

NewYearScene::NewYearScene(Canvas* canvas, const uint16_t* bottoms)
    : Animation(canvas, nullptr),
      countdown(bottoms),
      street(),
      calm(canvas, 3, 5, 3600),
      frantic(canvas, 7, 8, 10),
      sky(kStrands, kSkyUnits),
      // About a shell every second and a half, 600 sparks at most (36 bytes
      // each).
      fireworks(&sky, 45, 6, 600) {
    calm.addPalette(kWarmPalette);
    frantic.addPalette(RedGreenWhitePalette);
    frantic.addPalette(RetroC9Palette);
    frantic.addPalette(FairyLightPalette);
}

void NewYearScene::setMidnight(int64_t us, int y) {
    midnightUs = us;
    year = y;
}

double NewYearScene::secondsLeft() const {
    return (double)(midnightUs - (int64_t)nowUs) / 1e6;
}

void NewYearScene::init() {
    current = newyear::phaseFor(secondsLeft(), countdown.total(),
                                (double)kNewYearCelebrateSeconds);
    calm.init();
    frantic.init();
    sky.fill(RGB::Black);
    fireworks.init();
    fireworksOwedUs = 0;
    showLog("New Year: %s, %d s to %d", newyear::phaseName(current),
            (int)secondsLeft(), year);
}

void NewYearScene::stepAt(Animation& a, int fps, uint32_t& owedUs,
                          uint32_t frameUs) {
    uint32_t period = 1000000 / fps;
    owedUs += frameUs;
    int n = 0;
    while (owedUs >= period && n < 4) {
        owedUs -= period;
        a.step();
        n++;
    }
    if (owedUs >= period) {
        owedUs = 0;  // Too far behind; don't try to catch up.
    }
}

void NewYearScene::darkenGround() {
    for (int s = 0; s < kStrands; s++) {
        for (int x = 0; x < kHeight && !countdown.aboveGround(x, s); x++) {
            canvas->set(x, s, RGB::Black);
        }
    }
}

void NewYearScene::drawDigits(const char* text, float height,
                              const RGB& color, int alpha) {
    Canvas* c = canvas;
    newyear::Digits::draw(
        street, text, newyear::kTextAcross, newyear::kTextUp, height,
        [c, &color, alpha](int x, int s, int coverage) {
            uint8_t a = (uint8_t)(coverage * alpha / 255);
            RGB under = c->get(x, s);
            c->set(x, s, under.lerp8(color, a));
        });
}

void NewYearScene::drawCountdown(double s) {
    //
    // Warm twinkles, then put out the pixels whose seconds are up.
    calm.step();
    int glow = newyear::Countdown<kStrands, kHeight>::glowLevel(s);
    Canvas* c = canvas;
    countdown.each([c, s, glow](int x, int strand, int i) {
        int level = newyear::Countdown<kStrands, kHeight>::level(i, s);
        if (level == 0) {
            c->set(x, strand, RGB::Black);
        } else if (level < 0) {
            c->set(x, strand, kGlow.scale8((uint8_t)glow));
        }
    });
}

void NewYearScene::drawFinalMinute(double s) {
    //
    // The whole tree lights up again with fast, dense twinkles that flare
    // on each tick and fade through the second, like a heartbeat.
    frantic.step();
    float frac = (float)(s - floor(s));
    uint8_t level = (uint8_t)(90 + 165 * frac);
    for (int y = 0; y < kStrands; y++) {
        for (int x = 0; x < kHeight; x++) {
            RGB c = canvas->get(x, y);
            if (c) {
                c.nscale8_video(level);
                canvas->set(x, y, c);
            }
        }
    }
    //
    // And the seconds left, big, over the top.
    char text[4];
    snprintf(text, sizeof(text), "%d", (int)ceil(s));
    drawDigits(text, newyear::fitHeight(text, newyear::kMinuteHeight),
               RGB(255, 252, 245), 230);
}

void NewYearScene::drawFinalTen(double s) {
    canvas->clear();
    int digit = (int)ceil(s);
    //
    // How far through this digit's second we are, 0 to 1.
    float t = (float)(digit - s);
    char text[4];
    snprintf(text, sizeof(text), "%d", digit);
    float to = newyear::fitHeight(text, newyear::kZoomTo);
    float height = newyear::kZoomFrom + (to - newyear::kZoomFrom) * t;
    //
    // In quickly, out over the last quarter of the second.
    float a = t / 0.1f;
    if (a > 1) {
        a = 1;
    }
    if (t > 0.75f) {
        a *= (1.0f - t) / 0.25f;
    }
    drawDigits(text, height, kDigitColors[digit % 5], (int)(a * 255));
}

void NewYearScene::drawSky() {
    //
    // Each tree pixel takes the sky at its height in units, blended between
    // the two rows of the sky either side.
    for (int x = 0; x < kHeight; x++) {
        float u = street.middle(x);
        if (u >= kSkyUnits - 1) {
            for (int s = 0; s < kStrands; s++) {
                canvas->set(x, s, RGB::Black);
            }
            continue;
        }
        int row = (int)u;
        uint8_t f = (uint8_t)((u - (float)row) * 255);
        for (int s = 0; s < kStrands; s++) {
            canvas->set(x, s, sky.get(s, row).lerp8(sky.get(s, row + 1), f));
        }
    }
}

void NewYearScene::drawCelebration(double s) {
    float since = (float)-s;
    //
    // Fireworks in street units on the sky, laid onto the tree. They open
    // with a barrage.
    fireworks.setFinale(since < 20);
    stepAt(fireworks, kFireworksFps, fireworksOwedUs, getFrameUs());
    drawSky();

    if (since < 60) {
        //
        // The new year, shimmering between gold and white, as big as fits.
        char text[8];
        snprintf(text, sizeof(text), "%d", year);
        uint8_t shimmer = (uint8_t)(127 + 127 * sinf(since * 6));
        drawDigits(text, newyear::fitHeight(text, 20),
                   kGold.lerp8(RGB(255, 255, 255), shimmer / 2), 255);
    }

    //
    // A flash at the stroke of midnight.
    if (since < 0.5f) {
        uint8_t flash = (uint8_t)(255 * (1 - since / 0.5f));
        for (int y = 0; y < kStrands; y++) {
            for (int x = 0; x < kHeight; x++) {
                RGB under = canvas->get(x, y);
                canvas->set(x, y, under.lerp8(RGB(255, 255, 255), flash));
            }
        }
    }
}

bool NewYearScene::step() {
    aw.start();
    double s = secondsLeft();
    newyear::Phase p = newyear::phaseFor(s, countdown.total(),
                                         (double)kNewYearCelebrateSeconds);
    if (p != current) {
        showLog("New Year: %s", newyear::phaseName(p));
        canvas->clear();
        if (p == newyear::CELEBRATE) {
            sky.fill(RGB::Black);
            fireworks.init();
        }
        current = p;
    }
    switch (current) {
        case newyear::BEFORE:
            //
            // Only for a moment, if at all: the tree's animator starts this
            // scene when the countdown starts.
            calm.step();
            break;
        case newyear::COUNTDOWN:
            drawCountdown(s);
            break;
        case newyear::FINAL_MINUTE:
            drawFinalMinute(s);
            break;
        case newyear::FINAL_TEN:
            drawFinalTen(s);
            break;
        case newyear::CELEBRATE:
            drawCelebration(s);
            break;
        case newyear::AFTER:
            canvas->clear();
            break;
    }
    darkenGround();
    aw.finish();
    return true;
}

}  // namespace show
