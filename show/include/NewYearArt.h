#ifndef NEW_YEAR_ART_H
#define NEW_YEAR_ART_H

#pragma once

// The drawing behind the MegaTree's New Year's Eve countdown
// (NewYearScene.h), in plain C++ with no Pico dependencies, so show/test can
// draw it on a computer.
//
// Canvas coordinates as everywhere in the show: x up the strand from the
// bottom, y the strand, left to right from the street.
//
// Big digits and the fireworks are laid out in "street units", the same model
// as CitgoSign.h, SantaFace.h and ConeGrid.h: one unit across is the gap
// between two strands, and one unit up is that same distance at that height,
// pxPerUnitAtBottom pixels at the bottom of the tree and fewer further up,
// where the strands come together. A shape drawn in units looks the right
// shape from the street.

#include <math.h>
#include <stdint.h>

namespace newyear {

struct Color {
    uint8_t r, g, b;
};

/// @brief Mixes `top` over `under`, a out of 255 of it.
inline Color mix(const Color& under, const Color& top, int a) {
    return Color{(uint8_t)(under.r + (top.r - under.r) * a / 255),
                 (uint8_t)(under.g + (top.g - under.g) * a / 255),
                 (uint8_t)(under.b + (top.b - under.b) * a / 255)};
}

/// @brief The parts of the countdown, by how long it is until midnight.
enum Phase : uint8_t {
    /// @brief Before the countdown: the tree plays the ordinary show.
    BEFORE,
    /// @brief One pixel goes dark a second, from the top of the tree down,
    /// so the lit part is the time left. Twinkles in the lit part.
    COUNTDOWN,
    /// @brief The last minute: the whole tree lights up again with fast,
    /// dense twinkles that pulse with each second, the seconds left over
    /// them.
    FINAL_MINUTE,
    /// @brief The last ten seconds: big digits zoom in, one a second.
    FINAL_TEN,
    /// @brief Midnight: a flash, fireworks, and the new year in big digits
    /// for the first minute.
    CELEBRATE,
    /// @brief After the celebration (the show's lights are off by then).
    AFTER,
};

inline const char* phaseName(Phase p) {
    switch (p) {
        case BEFORE:
            return "before the countdown";
        case COUNTDOWN:
            return "countdown";
        case FINAL_MINUTE:
            return "final minute";
        case FINAL_TEN:
            return "final ten";
        case CELEBRATE:
            return "celebrate";
        case AFTER:
            return "after";
    }
    return "?";
}

/// @param secondsLeft seconds until midnight, negative after it
/// @param countdownSeconds how long the countdown takes (Countdown::total)
/// @param celebrateSeconds how long the celebration lasts after midnight
inline Phase phaseFor(double secondsLeft, int countdownSeconds,
                      double celebrateSeconds) {
    if (secondsLeft > countdownSeconds) {
        return BEFORE;
    }
    if (secondsLeft > 60) {
        return COUNTDOWN;
    }
    if (secondsLeft > 10) {
        return FINAL_MINUTE;
    }
    if (secondsLeft > 0) {
        return FINAL_TEN;
    }
    if (secondsLeft > -celebrateSeconds) {
        return CELEBRATE;
    }
    return AFTER;
}

/// @brief Which pixel goes dark when in the countdown. Pixels lying on the
/// ground (TreeBottoms.h) don't count: they stay dark. The rest are numbered
/// from the bottom of the tree up, and at each height from the right-hand
/// strand to the left, so the top goes dark first and the dark creeps down
/// the tree a row at a time, each row going out left to right. Pixel i stays
/// lit until i + 1 seconds are left, glows as it goes out over its last
/// second, and is dark from i seconds left.
template <int STRANDS, int HEIGHT>
class Countdown {
   public:
    Countdown(const uint16_t* bottoms) {
        for (int s = 0; s < STRANDS; s++) {
            bottom[s] = bottoms != nullptr ? bottoms[s] : 0;
        }
        n = 0;
        for (int x = 0; x < HEIGHT; x++) {
            for (int s = STRANDS - 1; s >= 0; s--) {
                if (x >= bottom[s]) {
                    n++;
                }
            }
        }
    }

    /// @brief How many pixels count down, which is how many seconds the
    /// countdown takes.
    int total() const { return n; }

    /// @brief Whether the pixel at (x, strand) is off the ground.
    bool aboveGround(int x, int strand) const { return x >= bottom[strand]; }

    /// @brief Goes through every pixel off the ground with its number:
    /// visit(x, strand, i).
    template <typename Visit>
    void each(Visit visit) const {
        int i = 0;
        for (int x = 0; x < HEIGHT; x++) {
            for (int s = STRANDS - 1; s >= 0; s--) {
                if (x >= bottom[s]) {
                    visit(x, s, i++);
                }
            }
        }
    }

    /// @brief How lit pixel i is with secondsLeft to go, out of 255: 255
    /// while it's lit, 0 once it's out. -1 for the one going out this
    /// second, which the caller draws as a glow (glowLevel).
    static int level(int i, double secondsLeft) {
        if (secondsLeft > i + 1) {
            return 255;
        }
        if (secondsLeft <= i) {
            return 0;
        }
        return -1;
    }

    /// @brief How bright the pixel going out glows, out of 255: full as it
    /// starts going and fading to nothing over its second.
    static int glowLevel(double secondsLeft) {
        double f = secondsLeft - floor(secondsLeft);
        return (int)(f * 255);
    }

   private:
    uint16_t bottom[STRANDS];
    int n;
};

/// @brief The street-unit geometry of the tree: how far up a pixel is in
/// units, and back.
template <int STRANDS, int HEIGHT>
class Street {
   public:
    static constexpr int kSamples = 3;

    explicit Street(float pxPerUnitAtBottom = 6.4f)
        : k((float)HEIGHT / pxPerUnitAtBottom) {
        for (int x = 0; x < HEIGHT; x++) {
            for (int j = 0; j < kSamples; j++) {
                sub[x][j] = unitsAt((float)x + ((float)j + 0.5f) / kSamples);
            }
            mid[x] = unitsAt((float)x + 0.5f);
        }
    }

    /// @brief How many units up a point px pixels up the strand is.
    float unitsAt(float px) const {
        if (px >= HEIGHT - 0.01f) {
            px = HEIGHT - 0.01f;
        }
        return -k * logf(1.0f - px / (float)HEIGHT);
    }

    /// @brief How many pixels up the strand a point u units up is.
    float pxAt(float u) const {
        return (float)HEIGHT * (1.0f - expf(-u / k));
    }

    /// @brief Units up of the middle of pixel x.
    float middle(int x) const { return mid[x]; }

    /// @brief Units up of sample j (0 to kSamples - 1) within pixel x.
    float sample(int x, int j) const { return sub[x][j]; }

   private:
    float k;
    float sub[HEIGHT][kSamples];
    float mid[HEIGHT];
};

/// @brief Draws digits from a little 5x7 font at any size in street units,
/// shading each pixel by how much of it the glyph covers, so they grow
/// smoothly rather than a pixel at a time.
class Digits {
   public:
    static constexpr int kGlyphW = 5;
    static constexpr int kGlyphH = 7;
    static constexpr int kAdvance = 6;

    /// @brief The width of a string of digits in font units (a digit is 5
    /// wide and 7 tall, with 1 between digits).
    static int unitWidth(const char* text) {
        int n = 0;
        while (text[n]) {
            n++;
        }
        return n == 0 ? 0 : n * kAdvance - 1;
    }

    /// @brief Whether the point (col, row) in font units, from the top left
    /// of the text, is in a lit part of a glyph.
    static bool lit(const char* text, int n, float col, float row) {
        static const uint8_t glyphs[10][kGlyphH] = {
            {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 0
            {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},  // 1
            {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},  // 2
            {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},  // 3
            {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},  // 4
            {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},  // 5
            {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},  // 6
            {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},  // 7
            {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},  // 8
            {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},  // 9
        };
        if (col < 0 || row < 0 || row >= kGlyphH) {
            return false;
        }
        int ci = (int)(col / kAdvance);
        if (ci >= n) {
            return false;
        }
        int c = (int)col - ci * kAdvance;
        if (c >= kGlyphW) {
            return false;
        }
        char ch = text[ci];
        if (ch < '0' || ch > '9') {
            return false;
        }
        return glyphs[ch - '0'][(int)row] & (0x10 >> c);
    }

    /// @brief Draws a string of digits centered on a point.
    /// @param street the tree's geometry
    /// @param text the digits (anything else is a space)
    /// @param across the center, in strands from the left edge of strand 0
    /// (16 is the middle of 32 strands)
    /// @param up the center, in units up from the bottom
    /// @param height how tall the digits are, in units
    /// @param blend called as blend(x, strand, coverage) for every pixel the
    /// text touches, coverage out of 255
    template <int STRANDS, int HEIGHT, typename Blend>
    static void draw(const Street<STRANDS, HEIGHT>& street, const char* text,
                     float across, float up, float height, Blend blend) {
        int n = 0;
        while (text[n]) {
            n++;
        }
        if (n == 0 || height <= 0) {
            return;
        }
        constexpr int S = Street<STRANDS, HEIGHT>::kSamples;
        float unit = height / kGlyphH;
        float width = (float)unitWidth(text) * unit;
        float left = across - width / 2;
        float top = up + height / 2;
        float bottom = up - height / 2;
        int s0 = (int)floorf(left);
        int s1 = (int)ceilf(left + width);
        int x0 = (int)floorf(street.pxAt(bottom > 0 ? bottom : 0));
        int x1 = (int)ceilf(street.pxAt(top));
        s0 = s0 < 0 ? 0 : s0;
        s1 = s1 > STRANDS - 1 ? STRANDS - 1 : s1;
        x0 = x0 < 0 ? 0 : x0;
        x1 = x1 > HEIGHT - 1 ? HEIGHT - 1 : x1;
        for (int s = s0; s <= s1; s++) {
            for (int x = x0; x <= x1; x++) {
                int hits = 0;
                for (int i = 0; i < S; i++) {
                    float col = ((float)s + ((float)i + 0.5f) / S - left) / unit;
                    for (int j = 0; j < S; j++) {
                        float row = (top - street.sample(x, j)) / unit;
                        if (lit(text, n, col, row)) {
                            hits++;
                        }
                    }
                }
                if (hits > 0) {
                    blend(x, s, hits * 255 / (S * S));
                }
            }
        }
    }
};

/// @brief Where the countdown's big digits go, in units: across the middle
/// of the tree, and high up the tree (Steve 2026-12-02: pictures and text
/// read best higher up, where the strands are closer together).
constexpr float kTextAcross = 16.0f;
constexpr float kTextUp = 22.0f;  // About pixel 100, half way up.

/// @brief The height of the last minute's seconds, in units.
constexpr float kMinuteHeight = 14.0f;

/// @brief The height of the last ten seconds' digit as it zooms in, from the
/// start of its second to the end, in units. "10" is capped to fit across.
constexpr float kZoomFrom = 8.0f;
constexpr float kZoomTo = 27.0f;

/// @brief The widest text across the tree, in strands.
constexpr float kMaxTextWidth = 30.0f;

/// @brief The height in units that fits text across the tree, or `want` if
/// that's smaller.
inline float fitHeight(const char* text, float want) {
    float fit = kMaxTextWidth * Digits::kGlyphH / (float)Digits::unitWidth(text);
    return want < fit ? want : fit;
}

}  // namespace newyear

#endif
