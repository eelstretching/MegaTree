#ifndef SANTA_FACE_H
#define SANTA_FACE_H

#pragma once

// Santa's face on the MegaTree, the way people put one on a tree: a red hat
// with a white fur trim and a pompom flopping over to one side, a big red
// nose, rosy cheeks, two eyes and a big white beard and mustache. It takes
// turns with the Citgo sign in the last scene of the loop (see
// ShowTreeAnimator::setSantaFace).
//
// It's big, to read from the street, so it moves in place: the pompom's fur
// shimmers and glints now and then, the nose glows softly, every so often
// Santa winks, and every so often he laughs, "ho ho ho": the whole face
// bounces up a few pixels three times, with his mouth open each time.
//
// The canvas and units are the same as CitgoSign.h's: x runs up the strand
// from the bottom, y is the strand, left to right from the street, and the
// face is laid out in "street" units, one unit being the distance between
// two strands at that height, so it comes out the right shape although the
// strands get closer together towards the top. It sits high on the tree, the
// beard's tip about 68 pixels up, where the strands are close enough together
// for a picture to read (Steve 2026-12-02).
//
// Which part of the face every pixel is in never changes, so it's worked out
// once (layout()), and each frame only looks up colors. Everything goes by
// the time since the scene started, so it's the same at any frame rate, on
// every prop and after a reboot. Plain C++ with no Pico dependencies, so
// show/test can draw it on a computer.

#include <math.h>
#include <stdint.h>

namespace santaface {

struct Color {
    uint8_t r, g, b;
};

/// @brief What a pixel shows.
enum Part : uint8_t {
    /// @brief Not the face: the background shows through.
    NONE,
    BEARD,
    MUSTACHE,
    MOUTH,
    /// @brief Beard, but mouth while he laughs (his mouth open).
    MOUTH_OPEN,
    SKIN,
    CHEEK,
    NOSE,
    /// @brief The eye on the street's left, and the one that winks.
    EYE_LEFT,
    EYE_RIGHT,
    HAT,
    TRIM,
    POMPOM,
};

/// @brief Where the face goes and how big it is. Distances are in street
/// units (see above): u runs across the strands (strand i covers i to i + 1,
/// the middle of the tree is 16), v up the tree from the tip of the beard.
struct Shape {
    int strands = 32;
    /// @brief Where the strands would meet, in pixels up them: the top of
    /// the MegaTree's 200, or far above the top of a tree that's nearly a
    /// cylinder (the office tree's, whose canvas is the template's HEIGHT).
    int height = 200;
    /// @brief How many pixels up the strand one unit is at the bottom of the
    /// tree (it shrinks to nothing at the top). The same as SantaTeam's and
    /// CitgoSign's.
    float pxPerUnitAtBottom = 6.4f;
    /// @brief How far up the tree the tip of the beard is, in pixels.
    int chinPx = 68;
    /// @brief The middle of the face, across the strands.
    float mid = 16;
    /// @brief How many units of the face one strand gap is: 1 on the
    /// MegaTree, more to fit the face onto fewer strands (the office tree's).
    float unitsPerStrand = 1;
};

/// @brief The colors.
namespace colors {
constexpr Color kBeard = {120, 120, 130};
constexpr Color kMustache = {175, 175, 185};
constexpr Color kMouth = {60, 0, 2};
constexpr Color kSkin = {185, 90, 58};
constexpr Color kCheek = {210, 40, 45};
constexpr Color kNose = {255, 0, 0};
constexpr Color kEye = {4, 8, 40};
constexpr Color kHat = {175, 0, 0};
constexpr Color kTrim = {170, 170, 178};
constexpr Color kPompom = {185, 185, 195};
constexpr Color kGlint = {255, 255, 255};
}  // namespace colors

/// @brief The touches' timing, in microseconds.
namespace timing {
/// @brief Santa winks (the eye on the street's right) this often, the first
/// time this far into the scene, for this long.
constexpr int64_t kWinkEveryUs = 17000000;
constexpr int64_t kFirstWinkUs = 6000000;
constexpr int64_t kWinkUs = 600000;
/// @brief The nose glows from dim to full and back once in this long.
constexpr int64_t kNoseUs = 3000000;
/// @brief The pompom's fur shimmers, each pixel once in about this long,
/// and a pixel glints white for kGlintUs about this often.
constexpr int64_t kShimmerUs = 2500000;
constexpr int64_t kGlintEveryUs = 7000000;
constexpr int64_t kGlintUs = 250000;
/// @brief Santa laughs this often, the first time this far into the scene:
/// kHos bounces of kHoUs each, kHoPx pixels up at the top of each.
constexpr int64_t kLaughEveryUs = 20000000;
constexpr int64_t kFirstLaughUs = 12000000;
constexpr int64_t kHoUs = 550000;
constexpr int kHos = 3;
constexpr int kHoPx = 3;
}  // namespace timing

/// @brief The face: where every pixel is, worked out once, and how it's lit
/// at any moment.
template <int STRANDS = 32, int HEIGHT = 200>
class Face {
    Shape s;
    Part parts[STRANDS][HEIGHT] = {};

    /// @brief How far up the tree a pixel's middle is, in units from the
    /// bottom.
    float unitsUp(float px) const {
        float r = 1.0f - px / (float)s.height;
        if (r < 0.001f) {
            r = 0.001f;
        }
        return -((float)s.height / s.pxPerUnitAtBottom) * logf(r);
    }

    static float sq(float a) { return a * a; }

    /// @brief Whether (u, v) is inside an ellipse.
    static bool inEllipse(float u, float v, float cu, float cv, float ru,
                          float rv) {
        return sq((u - cu) / ru) + sq((v - cv) / rv) <= 1.0f;
    }

    /// @brief Whether (u, v) is inside the hat: a cone from the trim that
    /// curls over to the right and droops, its spine a curve from the middle
    /// of the trim to the pompom, getting thinner along the way.
    bool inHat(float u, float v) const {
        const float u0 = s.mid, v0 = 19.8f, u1 = s.mid + 3, v1 = 39,
                    u2 = s.mid + 12.5f, v2 = 27;
        const int kSteps = 48;
        for (int i = 0; i <= kSteps; i++) {
            float t = (float)i / kSteps;
            float a = (1 - t) * (1 - t), b = 2 * t * (1 - t), c = t * t;
            float su = a * u0 + b * u1 + c * u2;
            float sv = a * v0 + b * v1 + c * v2;
            float w = 0.9f + 10.0f * powf(1 - t, 1.25f);
            if (sq(u - su) + sq(v - sv) <= w * w) {
                return true;
            }
        }
        return false;
    }

    /// @brief Which part of the face a point is in. v is from the tip of the
    /// beard.
    Part partAt(float u, float v) const {
        const float m = s.mid;
        if (sq(u - (m + 12.5f)) + sq(v - 26) <= sq(2.9f)) {
            return POMPOM;
        }
        //
        // The fur trim: a band with rounded ends across the bottom of the hat.
        float tu = u < m - 10.5f ? m - 10.5f : (u > m + 10.5f ? m + 10.5f : u);
        if (sq(u - tu) + sq(v - 19.6f) <= sq(1.9f)) {
            return TRIM;
        }
        if (v > 19.6f && inHat(u, v)) {
            return HAT;
        }
        if (v > 19.6f) {
            return NONE;
        }
        if (inEllipse(u, v, m - 3.5f, 16.2f, 0.85f, 1.0f)) {
            return EYE_LEFT;
        }
        if (inEllipse(u, v, m + 3.5f, 16.2f, 0.85f, 1.0f)) {
            return EYE_RIGHT;
        }
        if (sq(u - m) + sq(v - 12.6f) <= sq(1.9f)) {
            return NOSE;
        }
        if (sq(u - (m - 4.7f)) + sq(v - 13.0f) <= sq(1.5f) ||
            sq(u - (m + 4.7f)) + sq(v - 13.0f) <= sq(1.5f)) {
            return CHEEK;
        }
        if (inEllipse(u, v, m - 2.6f, 10.6f, 3.4f, 1.3f) ||
            inEllipse(u, v, m + 2.6f, 10.6f, 3.4f, 1.3f)) {
            return MUSTACHE;
        }
        if (inEllipse(u, v, m, 8.8f, 1.3f, 0.7f)) {
            return MOUTH;
        }
        if (inEllipse(u, v, m, 8.3f, 1.9f, 1.4f)) {
            return MOUTH_OPEN;
        }
        if (v >= 11.5f && inEllipse(u, v, m, 15.3f, 8.6f, 4.6f)) {
            return SKIN;
        }
        if (inEllipse(u, v, m, 13, 10.5f, 13)) {
            return BEARD;
        }
        return NONE;
    }

    static uint32_t hash(uint32_t a) {
        a ^= a >> 16;
        a *= 0x7feb352d;
        a ^= a >> 15;
        a *= 0x846ca68b;
        a ^= a >> 16;
        return a;
    }

    static Color scale(const Color& c, int a) {
        return Color{(uint8_t)(c.r * a / 255), (uint8_t)(c.g * a / 255),
                     (uint8_t)(c.b * a / 255)};
    }

   public:
    explicit Face(const Shape& shape = Shape()) : s(shape) { layout(); }

    /// @brief Works out which part of the face every pixel is in.
    void layout() {
        float chin = unitsUp((float)s.chinPx);
        for (int y = 0; y < STRANDS; y++) {
            for (int x = 0; x < HEIGHT; x++) {
                float u = s.mid + ((float)y + 0.5f - s.mid) * s.unitsPerStrand;
                float v = (unitsUp((float)x + 0.5f) - chin) * s.unitsPerStrand;
                parts[y][x] = partAt(u, v);
            }
        }
    }

    Part part(int x, int y) const {
        if (x < 0 || x >= HEIGHT || y < 0 || y >= STRANDS) {
            return NONE;
        }
        return parts[y][x];
    }

    /// @brief Whether Santa's winking at a moment.
    /// @param t the time since the scene started
    static bool winking(int64_t t) {
        using namespace timing;
        if (t < kFirstWinkUs) {
            return false;
        }
        return (t - kFirstWinkUs) % kWinkEveryUs < kWinkUs;
    }

    /// @brief Where Santa is in a laugh at a moment.
    /// @param t the time since the scene started
    /// @param mouthOpen set to whether his mouth's open
    /// @return how many pixels up the face is bounced
    static int laugh(int64_t t, bool& mouthOpen) {
        using namespace timing;
        mouthOpen = false;
        if (t < kFirstLaughUs) {
            return 0;
        }
        int64_t into = (t - kFirstLaughUs) % kLaughEveryUs;
        if (into >= kHos * kHoUs) {
            return 0;
        }
        float phase = (float)(into % kHoUs) / (float)kHoUs;
        mouthOpen = phase > 0.1f && phase < 0.75f;
        return (int)lroundf((float)kHoPx * sinf(3.1415927f * phase));
    }

    /// @brief How bright the nose is at a moment, out of 255.
    static int noseLevel(int64_t t) {
        float phase = (float)(t % timing::kNoseUs) / (float)timing::kNoseUs;
        return 190 + (int)(65.0f * (0.5f - 0.5f * cosf(6.2831853f * phase)));
    }

    /// @brief Draws the face at a moment. Pixels outside it are left alone.
    /// @param set called as set(x, y, color) for every pixel of the face
    template <typename Set>
    void draw(int64_t t, Set setPixel) const {
        using namespace timing;
        bool wink = winking(t);
        bool mouthOpen;
        int up = laugh(t, mouthOpen);
        Color nose = scale(colors::kNose, noseLevel(t));
        for (int y = 0; y < STRANDS; y++) {
            for (int x = HEIGHT - 1 - up; x >= 0; x--) {
                // Bounced up: what's laid out at x is drawn at x + up.
                auto set = [&](int, int, const Color& c) { setPixel(x + up, y, c); };
                switch (parts[y][x]) {
                    case NONE:
                        break;
                    case BEARD:
                        set(x, y, colors::kBeard);
                        break;
                    case MUSTACHE:
                        set(x, y, colors::kMustache);
                        break;
                    case MOUTH:
                        set(x, y, colors::kMouth);
                        break;
                    case MOUTH_OPEN:
                        set(x, y, mouthOpen ? colors::kMouth : colors::kBeard);
                        break;
                    case SKIN:
                        set(x, y, colors::kSkin);
                        break;
                    case CHEEK:
                        set(x, y, colors::kCheek);
                        break;
                    case NOSE:
                        set(x, y, nose);
                        break;
                    case EYE_LEFT:
                        set(x, y, colors::kEye);
                        break;
                    case EYE_RIGHT:
                        set(x, y, wink ? colors::kSkin : colors::kEye);
                        break;
                    case HAT:
                        set(x, y, colors::kHat);
                        break;
                    case TRIM:
                        set(x, y, colors::kTrim);
                        break;
                    case POMPOM: {
                        //
                        // Each pixel shimmers between 70% and full at its
                        // own pace, and now and then glints white.
                        uint32_t h = hash((uint32_t)(y * HEIGHT + x) * 2654435761u);
                        int64_t period = kShimmerUs / 2 + (int64_t)(h % 1024) * kShimmerUs / 1024;
                        int64_t offset = (int64_t)(h >> 10 & 0xfff) * period / 4096;
                        float phase = (float)((t + offset) % period) / (float)period;
                        int a = 180 + (int)(75.0f * (0.5f - 0.5f * cosf(6.2831853f * phase)));
                        int64_t glintPeriod = kGlintEveryUs / 2 +
                                              (int64_t)(h >> 22 & 0x3ff) * kGlintEveryUs / 1024;
                        int64_t glintOffset = (int64_t)(h % 4093) * glintPeriod / 4093;
                        if ((t + glintOffset) % glintPeriod < kGlintUs) {
                            set(x, y, colors::kGlint);
                        } else {
                            set(x, y, scale(colors::kPompom, a));
                        }
                        break;
                    }
                }
            }
        }
    }
};

}  // namespace santaface

#endif
