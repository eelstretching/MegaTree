#include "BandColors.h"

#include <math.h>

static constexpr double kPhaseScale = 4294967296.0;  // 2^32: one cycle

/// @brief A smooth 0..1 step as x goes from 0 to 1.
static float smooth(float x) {
    if (x <= 0) {
        return 0;
    }
    if (x >= 1) {
        return 1;
    }
    return x * x * (3 - 2 * x);
}

static uint8_t lerp8(uint8_t a, uint8_t b, uint8_t t) {
    return (uint8_t)(a + (((int)b - (int)a) * t + (b >= a ? 127 : -127)) / 255);
}

static RGB lerp(const RGB& a, const RGB& b, uint8_t t) {
    return RGB(lerp8(a.r, b.r, t), lerp8(a.g, b.g, t), lerp8(a.b, b.b, t));
}

BandColors::BandColors(float secondsPerSet, float blendSeconds,
                       float softness, float seam)
    : usPerSet((uint64_t)(secondsPerSet * 1e6f)),
      blendUs((uint64_t)(blendSeconds * 1e6f)) {
    if (usPerSet == 0) {
        usPerSet = 1;
    }
    if (blendUs > usPerSet) {
        blendUs = usPerSet;
    }
    //
    // How much a band shows at a point v band widths from its start: d is
    // how far inside it the point is, negative outside. The seam pulls the
    // band back from its edges, and the blend is softness wide. With
    // softness up to 1 a band only reaches into its next-door neighbours.
    float soft = softness > 0.01f ? softness : 0.01f;
    if (soft > 1) {
        soft = 1;
    }
    auto show = [soft, seam](float v) {
        float d = v < 0 ? v : (v > 1 ? 1 - v : fminf(v, 1 - v));
        return (uint8_t)lrintf(smooth((d - seam / 2) / soft + 0.5f) * 255);
    };
    int n = 1 << kTableBits;
    for (int i = 0; i < n; i++) {
        float u = (i + 0.5f) / n;
        own[i] = show(u);
        before[i] = show(u + 1);
        after[i] = show(u - 1);
    }
}

void BandColors::add(std::initializer_list<RGB> colors) {
    add(std::vector<RGB>(colors));
}

void BandColors::add(const std::vector<RGB>& colors) {
    if (colors.empty()) {
        return;
    }
    sets.push_back(colors);
    if (now.empty()) {
        now = colors;
    }
}

void BandColors::update(uint64_t us) {
    if (sets.empty()) {
        return;
    }
    size_t n = sets.size();
    size_t i = (size_t)((us / usPerSet) % n);
    now = sets[i];
    uint64_t into = us % usPerSet;
    const std::vector<RGB>& next = sets[(i + 1) % n];
    if (n < 2 || blendUs == 0 || into < usPerSet - blendUs ||
        next.size() != now.size()) {
        return;
    }
    float t = (float)(into - (usPerSet - blendUs)) / (float)blendUs;
    uint8_t m = (uint8_t)lrintf(smooth(t) * 255);
    for (size_t c = 0; c < now.size(); c++) {
        now[c] = lerp(now[c], next[c], m);
    }
}

RGB BandColors::mix(uint32_t phase) const {
    uint32_t n = (uint32_t)now.size();
    if (n == 0) {
        return RGB::Black;
    }
    //
    // Which band of the cycle, and how far across it.
    uint64_t p = (uint64_t)phase * n;
    uint32_t band = (uint32_t)(p >> 32);
    uint32_t i = (uint32_t)p >> (32 - kTableBits);
    const RGB& c = now[band];
    const RGB& b = now[band == 0 ? n - 1 : band - 1];
    const RGB& a = now[band + 1 == n ? 0 : band + 1];
    uint32_t wc = own[i], wb = before[i], wa = after[i];
    uint32_t r = (c.r * wc + b.r * wb + a.r * wa + 127) / 255;
    uint32_t g = (c.g * wc + b.g * wb + a.g * wa + 127) / 255;
    uint32_t bl = (c.b * wc + b.b * wb + a.b * wa + 127) / 255;
    return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, bl > 255 ? 255 : bl);
}

uint32_t BandColors::toPhase(double cycles) {
    double f = cycles - floor(cycles);
    return (uint32_t)(uint64_t)(f * kPhaseScale);
}

uint32_t BandColors::travel(uint64_t us, uint64_t usPerCycle) {
    if (usPerCycle == 0) {
        return 0;
    }
    uint64_t into = us % usPerCycle;
    if (usPerCycle >> 32) {
        return toPhase((double)into / (double)usPerCycle);
    }
    return (uint32_t)((into << 32) / usPerCycle);
}
