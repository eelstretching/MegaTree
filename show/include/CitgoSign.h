#ifndef CITGO_SIGN_H
#define CITGO_SIGN_H

#pragma once

// A little of Boston's Citgo sign, the one over Kenmore Square that you see
// over the Green Monster at Fenway: the red triangle mark over blue CITGO
// letters, on a white panel in the middle of the MegaTree. The triangle is red
// neon: a solid triangle inside an outline, and like the real sign's neon
// they light one after the other, inside first, each with a stutter as it
// strikes, then hold, then go dark together and start again.
//
// The MegaTree's canvas has one row per strand: x runs up the strand from the
// bottom, and y is the strand, left to right from the street. The sign is
// laid out in "street" units, where one unit is the distance between two
// strands at that height, so the triangle comes out the right shape although
// the strands get closer together towards the top. A strand is a column one
// unit wide; going up the strand, a unit takes about six pixels near the
// bottom and fewer higher up (the same model as SantaTeam.h).
//
// Which part of the sign every pixel is in never changes, so it's worked out
// once (layout()), and each frame only looks up colors. Everything goes by
// the time since the scene started, so it's the same at any frame rate, on
// every prop and after a reboot. Plain C++ with no Pico dependencies, so
// show/test can draw it on a computer.

#include <math.h>
#include <stdint.h>

namespace citgo {

struct Color {
    uint8_t r, g, b;
};

/// @brief What a pixel shows.
enum Part : uint8_t {
    /// @brief Not the sign: the green and the twinkles show through.
    NONE,
    /// @brief The white panel the sign's painted on.
    PANEL,
    /// @brief The CITGO letters.
    LETTER,
    /// @brief The neon of the triangle: the solid middle, and the outline.
    TUBE_INNER,
    TUBE_OUTER,
};

/// @brief Where the sign goes and how big it is, in street units (see
/// above). u runs across the strands (strand i covers i to i + 1), v up the
/// tree.
struct Shape {
    int strands = 32;
    int height = 200;
    /// @brief How many pixels up the strand one unit is at the bottom of the
    /// tree (it shrinks to nothing at the top). The same as SantaTeam's.
    float pxPerUnitAtBottom = 6.4f;
    /// @brief The panel: its sides (strands left to right - 1), and how far
    /// up the bottom of it is, in pixels. Pictures read better higher up the
    /// tree, where the strands are closer together (Steve 2026-12-02).
    float panelLeft = 4;
    float panelRight = 28;
    int panelBottomPx = 50;
    /// @brief Space between the panel's bottom and the letters, and between
    /// the triangle's top and the panel's.
    float margin = 1.5f;
    /// @brief How tall one row of a letter is. Letters are 5 rows tall and
    /// one strand per column wide.
    float letterRow = 1.2f;
    /// @brief Space between the letters and the triangle.
    float gap = 2.0f;
    /// @brief The triangle's sides.
    float side = 20;
    /// @brief The outline is this thick, with this much white inside it
    /// before the solid middle.
    float tube = 1.6f;
    float tubeGap = 1.1f;
};

/// @brief The letters, 5 rows tall, top row first; '#' is lit.
namespace art {
constexpr const char* kC[] = {".###", "#...", "#...", "#...", ".###"};
constexpr const char* kI[] = {"#", "#", "#", "#", "#"};
constexpr const char* kT[] = {"###", ".#.", ".#.", ".#.", ".#."};
constexpr const char* kG[] = {".###", "#...", "#.##", "#..#", ".###"};
constexpr const char* kO[] = {".##.", "#..#", "#..#", "#..#", ".##."};
struct Glyph {
    int width;
    const char* const* rows;
};
constexpr Glyph kCitgo[] = {{4, kC}, {1, kI}, {3, kT}, {4, kG}, {4, kO}};
constexpr int kLetters = 5;
constexpr int kLetterRows = 5;
}  // namespace art

/// @brief The colors.
namespace colors {
constexpr Color kPanel = {120, 120, 128};
constexpr Color kLetter = {0, 45, 255};
constexpr Color kNeon = {255, 0, 0};
/// @brief A tube that isn't lit: a dull red on the white.
constexpr Color kNeonOff = {70, 8, 10};
}  // namespace colors

/// @brief The neon's timing, in microseconds.
namespace timing {
/// @brief Once round: the tubes light, hold, go dark, and wait.
constexpr int64_t kCycleUs = 13000000;
/// @brief When the first (inside) tube strikes, into each time round, and
/// how long after one tube the next one strikes.
constexpr int64_t kFirstUs = 600000;
constexpr int64_t kEveryUs = 1300000;
/// @brief When they all go dark, into each time round.
constexpr int64_t kOffUs = 10500000;
/// @brief A tube striking stutters on and off in steps this long, for
/// kStrikeSteps steps, before it stays on.
constexpr int64_t kStrikeStepUs = 50000;
constexpr int kStrikeSteps = 12;
/// @brief How it stutters, one bit per step, first step in the low bit.
/// Each tube starts at a different place in the pattern.
constexpr uint32_t kStrikePattern = 0xEED5A;
}  // namespace timing

/// @brief The sign: where every pixel is, worked out once, and how the neon
/// is lit at any moment.
template <int STRANDS = 32, int HEIGHT = 200>
class Sign {
    Shape s;
    Part parts[STRANDS][HEIGHT] = {};

    /// @brief How far up the tree a pixel's middle is, in units.
    float unitsUp(float px) const {
        float r = 1.0f - px / (float)s.height;
        if (r < 0.001f) {
            r = 0.001f;
        }
        return -((float)s.height / s.pxPerUnitAtBottom) * logf(r);
    }

    /// @brief Which part of the sign a point is in.
    Part partAt(float u, float v, float bottom) const {
        if (u < s.panelLeft || u > s.panelRight || v < bottom) {
            return NONE;
        }
        //
        // The letters, centered across the panel.
        float lettersBottom = bottom + s.margin;
        float lettersTop = lettersBottom + art::kLetterRows * s.letterRow;
        int width = -1;
        for (const art::Glyph& g : art::kCitgo) {
            width += g.width + 1;
        }
        float mid = (s.panelLeft + s.panelRight) / 2;
        if (v >= lettersBottom && v < lettersTop) {
            int row = art::kLetterRows - 1 - (int)((v - lettersBottom) / s.letterRow);
            int col = (int)floorf(u - (mid - width / 2.0f));
            for (const art::Glyph& g : art::kCitgo) {
                if (col >= 0 && col < g.width) {
                    return g.rows[row][col] == '#' ? LETTER : PANEL;
                }
                col -= g.width + 1;
            }
            return PANEL;
        }
        //
        // The triangle, point up: how far inside its nearest side the point
        // is decides which tube it's in, if any.
        float base = lettersTop + s.gap;
        float apex = base + s.side * 0.8660254f;
        float panelTop = apex + s.margin;
        if (v > panelTop) {
            return NONE;
        }
        float left = mid - s.side / 2;
        float right = mid + s.side / 2;
        float up = v - base;
        float d = up;
        float dl = (u - left) * 0.8660254f - up * 0.5f;
        float dr = (right - u) * 0.8660254f - up * 0.5f;
        d = dl < d ? dl : d;
        d = dr < d ? dr : d;
        if (d < 0) {
            return PANEL;
        }
        if (d < s.tube) {
            return TUBE_OUTER;
        }
        if (d < s.tube + s.tubeGap) {
            return PANEL;
        }
        return TUBE_INNER;
    }

   public:
    explicit Sign(const Shape& shape = Shape()) : s(shape) { layout(); }

    /// @brief Works out which part of the sign every pixel is in.
    void layout() {
        float bottom = unitsUp((float)s.panelBottomPx);
        for (int y = 0; y < STRANDS; y++) {
            for (int x = 0; x < HEIGHT; x++) {
                parts[y][x] = partAt((float)y + 0.5f, unitsUp((float)x + 0.5f), bottom);
            }
        }
    }

    Part part(int x, int y) const {
        if (x < 0 || x >= HEIGHT || y < 0 || y >= STRANDS) {
            return NONE;
        }
        return parts[y][x];
    }

    /// @brief How bright a tube is at a moment, out of 255.
    /// @param t the time since the scene started
    /// @param tube 0 for the solid middle, 1 for the outline
    static uint8_t tubeLevel(int64_t t, int tube) {
        using namespace timing;
        int64_t c = t % kCycleUs;
        if (c >= kOffUs) {
            return 0;
        }
        int64_t since = c - kFirstUs - tube * kEveryUs;
        if (since < 0) {
            return 0;
        }
        int step = (int)(since / kStrikeStepUs);
        if (step < kStrikeSteps) {
            int bit = (step + 6 * tube) % 20;
            return (kStrikePattern >> bit) & 1 ? 200 : 0;
        }
        //
        // Warming up to full over a moment after it has struck.
        int64_t warm = since - kStrikeSteps * kStrikeStepUs;
        if (warm < 400000) {
            return (uint8_t)(200 + 55 * warm / 400000);
        }
        return 255;
    }

    /// @brief Draws the sign at a moment. Pixels outside it are left alone.
    /// @param set called as set(x, y, color) for every pixel of the sign
    template <typename Set>
    void draw(int64_t t, Set set) const {
        uint8_t levels[2] = {tubeLevel(t, 0), tubeLevel(t, 1)};
        for (int y = 0; y < STRANDS; y++) {
            for (int x = 0; x < HEIGHT; x++) {
                Part p = parts[y][x];
                switch (p) {
                    case NONE:
                        break;
                    case PANEL:
                        set(x, y, colors::kPanel);
                        break;
                    case LETTER:
                        set(x, y, colors::kLetter);
                        break;
                    default: {
                        uint8_t a = levels[p - TUBE_INNER];
                        const Color& on = colors::kNeon;
                        const Color& off = colors::kNeonOff;
                        set(x, y,
                            Color{(uint8_t)((on.r * a + off.r * (255 - a)) / 255),
                                  (uint8_t)((on.g * a + off.g * (255 - a)) / 255),
                                  (uint8_t)((on.b * a + off.b * (255 - a)) / 255)});
                        break;
                    }
                }
            }
        }
    }
};

}  // namespace citgo

#endif
