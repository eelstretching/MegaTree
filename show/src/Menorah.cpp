#include "Menorah.h"

#include <math.h>

#include "Canvas.h"

//
// The layout, in canvas pixels: x runs up each strand from the bottom, and a
// strand is a canvas row. The menorah is centered on the middle strand, with
// a candle every kSpacing strands either side.
static constexpr int kSpacing = 3;
// Bottom of the foot, and where the arms meet the candles. It stands 40
// pixels up, since pictures read better higher up the tree where the strands
// are closer together (Steve 2026-12-02).
static constexpr int kFootX = 44;
static constexpr int kFootHalfWidth = 3;
static constexpr int kArmTopX = 100;
// How far down (in pixels) each arm dips, per strand it reaches out. The
// strands are a few inches apart and the pixels about an inch, so this makes
// the arms look round rather than flat.
static constexpr int kArmDepthPerStrand = 3;
static constexpr int kCandleLength = 24;
// The shamash stands this much higher than the other candles.
static constexpr int kShamashRaise = 10;
static constexpr int kFlameLength = 10;

// When the shamash lights after the scene starts, how long between one
// candle lighting and the next, and how long a flame takes to grow.
static constexpr int64_t kFirstLightUs = 1500000;
static constexpr int64_t kLightEveryUs = 1500000;
static constexpr int64_t kGrowUs = 800000;

static const RGB kGold(150, 120, 32);
static const RGB kCandle(80, 80, 95);

/// @brief A repeatable pseudo-random number from 0 to 1 for two integers.
static float hash01(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (h & 0xFFFFFF) / (float)0x1000000;
}

/// @brief Smooth value noise from 0 to 1: random values a whole unit of t
/// apart, eased into each other.
static float noise(uint32_t seed, float t) {
    float f = floorf(t);
    float u = t - f;
    u = u * u * (3 - 2 * u);
    uint32_t i = (uint32_t)(int32_t)f;
    return hash01(seed, i) * (1 - u) + hash01(seed, i + 1) * u;
}

static RGB scaled(const RGB& c, float f) {
    if (f <= 0) {
        return RGB(0, 0, 0);
    }
    if (f > 1) {
        f = 1;
    }
    return RGB((uint8_t)(c.r * f), (uint8_t)(c.g * f), (uint8_t)(c.b * f));
}

void Menorah::drawStand() {
    int c = ((int)canvas->getHeight() - 1) / 2;
    //
    // The foot and the stem, which carries on up to hold the shamash.
    for (int s = c - kFootHalfWidth; s <= c + kFootHalfWidth; s++) {
        canvas->set(kFootX, s, kGold);
        canvas->set(kFootX + 1, s, kGold);
    }
    for (int x = kFootX; x <= kArmTopX + kShamashRaise; x++) {
        canvas->set(x, c, kGold);
    }
    //
    // Four pairs of arms, each a half ellipse from the stem up to a pair of
    // candles. On each strand an arm fills from where it was on the next
    // strand in up to its own height, so it's a line rather than dots, and
    // the steep end of the curve is drawn on the candle's own strand: each
    // candle stands on a gold upright instead of a single pixel, so it sits
    // on the menorah even on the strands at the sides, which the street sees
    // edge on.
    for (int k = 1; k <= 4; k++) {
        int reach = k * kSpacing;
        float depth = (float)(reach * kArmDepthPerStrand);
        auto armX = [&](int d) {
            float r = (float)d / reach;
            return kArmTopX - (int)lroundf(depth * sqrtf(1 - r * r));
        };
        for (int d = 0; d <= reach; d++) {
            int to = armX(d);
            int from = d > 0 ? armX(d - 1) : to;
            for (int x = from; x <= to; x++) {
                canvas->set(x, c - d, kGold);
                canvas->set(x, c + d, kGold);
            }
        }
    }
}

void Menorah::drawFlame(int strand, int tipX, int seed, int64_t litUs) {
    if (litUs <= 0) {
        return;
    }
    float t = (float)elapsedUs() / 1000000.0f;
    //
    // A slow breath and a quicker flutter, both gentle.
    float flicker = 0.80f + 0.12f * noise(seed, t * 0.7f) +
                    0.08f * noise(seed + 100, t * 4.0f);
    float grow = litUs >= kGrowUs ? 1.0f : (float)litUs / kGrowUs;
    float length = kFlameLength * grow *
                   (0.75f + 0.35f * noise(seed + 200, t * 2.5f));
    //
    // Bright yellow at the wick, through orange, to a dim red tip.
    static const RGB colors[kFlameLength] = {
        RGB(255, 160, 40), RGB(255, 190, 70), RGB(255, 200, 80),
        RGB(255, 180, 60), RGB(255, 150, 30), RGB(250, 120, 15),
        RGB(235, 90, 5),   RGB(200, 60, 0),   RGB(150, 35, 0),
        RGB(90, 15, 0),
    };
    for (int i = 0; i < kFlameLength; i++) {
        float cover = length - i;  // How much of this pixel the flame fills.
        if (cover <= 0) {
            break;
        }
        canvas->set(tipX + 1 + i, strand,
                    scaled(colors[i], flicker * (cover < 1 ? cover : 1)));
    }
}

bool Menorah::step() {
    canvas->clear();
    drawStand();
    int c = ((int)canvas->getHeight() - 1) / 2;
    int64_t t = (int64_t)elapsedUs();

    //
    // The shamash, on top of the stem.
    int shamashBase = kArmTopX + kShamashRaise + 1;
    for (int x = shamashBase; x < shamashBase + kCandleLength; x++) {
        canvas->set(x, c, kCandle);
    }
    drawFlame(c, shamashBase + kCandleLength - 1, 0, t - kFirstLightUs);

    //
    // The eight candles, numbered from the right as seen from the street
    // (the highest strand). Tonight's are 0 to night - 1, and the shamash
    // lights them newest first, from the left.
    for (int i = 0; i < 8; i++) {
        int offset = i < 4 ? 4 - i : -(i - 3);
        int strand = c + offset * kSpacing;
        for (int x = kArmTopX + 1; x <= kArmTopX + kCandleLength; x++) {
            canvas->set(x, strand, kCandle);
        }
        if (i < night) {
            int order = night - i;  // 1 for the newest, lit first.
            drawFlame(strand, kArmTopX + kCandleLength, i + 1,
                      t - kFirstLightUs - order * kLightEveryUs);
        }
    }
    return true;
}
