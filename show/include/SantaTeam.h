#ifndef SANTA_TEAM_H
#define SANTA_TEAM_H

#pragma once

// Santa's sleigh and two reindeer (Rudolph in the lead) flying right to left
// across the MegaTree's canvas, which has one row per strand: x runs up the
// strand from the bottom, and y is the strand, left to right from the street.
//
// The pictures are drawn in strings the way they look from the street: one
// character per strand across, one row per "cell" up the strand. A cell is
// as tall as the strands are far apart at that height (about six pixels near
// the bottom, fewer higher up), so the pictures come out the right shape, and
// get a little smaller as the team climbs away up the tree.
//
// The team glides between strands rather than jumping a strand at a time: a
// picture column part way between two strands is shared between them. A
// trail of gold sparkles drifts behind the sleigh and fades.
//
// Everything goes by the time since the flight started, so it's the same at
// any frame rate, on every prop and after a reboot. Plain C++ with no Pico
// dependencies, so show/test can draw it on a computer.

#include <math.h>
#include <stdint.h>

namespace santa {

struct Color {
    uint8_t r, g, b;
};

/// @brief One frame of a picture: rows top to bottom, '.' is see-through.
struct Picture {
    int width;
    int height;
    const char* const* rows;
};

namespace art {

// Rudolph and Dasher, facing left, galloping through the air: legs stretched
// out (A) and tucked under (B). Rudolph's nose is the O.
constexpr const char* kRudolphA[] = {
    "A.A.....",
    ".AA.....",
    "ONN.....",
    "..NNNNNN",
    "..NNNNN.",
    "..N...N.",
    ".N.....N",
};
constexpr const char* kRudolphB[] = {
    "A.A.....",
    ".AA.....",
    "ONN.....",
    "..NNNNNN",
    "..NNNNN.",
    "...N.N..",
    "....N.N.",
};
constexpr const char* kDasherA[] = {
    "A.A.....",
    ".AA.....",
    "NNN.....",
    "..NNNNNN",
    "..NNNNN.",
    "..N...N.",
    ".N.....N",
};
constexpr const char* kDasherB[] = {
    "A.A.....",
    ".AA.....",
    "NNN.....",
    "..NNNNNN",
    "..NNNNN.",
    "...N.N..",
    "....N.N.",
};

// Santa in his sleigh, facing left: hat with its bobble trailing behind, face,
// beard, the sack of presents behind him, the red sleigh with gold trim, and
// the runner curling up at the front.
constexpr const char* kSleigh[] = {
    "......RRW...",
    ".....RRRR...",
    ".....WWWW...",
    ".....KKKW.E.",
    "....WWWWWEEE",
    "..G.RRRRREEE",
    ".GRRRRRRRRRR",
    ".GRRRRRRRRRR",
    "..GGGGGGGGGG",
    "G..G.....G..",
    ".GGGGGGGGGGG",
};

constexpr int kDeerWidth = 8;
constexpr int kDeerHeight = 7;
constexpr int kSleighWidth = 12;
constexpr int kSleighHeight = 11;

/// @brief The colors, by letter.
inline bool color(char c, Color& out) {
    switch (c) {
        case 'R': out = {220, 0, 0}; return true;      // Santa's suit, sleigh
        case 'W': out = {255, 255, 255}; return true;  // fur trim, beard
        case 'K': out = {255, 120, 70}; return true;   // face
        case 'E': out = {0, 150, 0}; return true;      // the sack
        case 'G': out = {255, 170, 0}; return true;    // gold trim, runners
        case 'H': out = {230, 150, 0}; return true;    // harness
        case 'N': out = {190, 75, 15}; return true;    // reindeer
        case 'A': out = {235, 175, 95}; return true;   // antlers
        case 'O': out = {255, 0, 0}; return true;      // Rudolph's nose
        default: return false;
    }
}

}  // namespace art

/// @brief How the team flies. The defaults suit the MegaTree: 32 strands of
/// 200.
struct FlightShape {
    int strands = 32;
    int height = 200;
    /// @brief How long the team takes to move one strand across.
    uint32_t usPerStrand = 300000;
    /// @brief Where the team's feet are, in pixels up the strands, at the
    /// right hand edge. It climbs by rise pixels on its way to the left hand
    /// edge, with a gentle swoop of wave pixels every waveStrands strands.
    float baseX = 36;
    float rise = 56;
    float wave = 5;
    float waveStrands = 18;
    /// @brief How many pixels up a strand make the distance between two
    /// strands, at the bottom of the tree. It falls to 0 at the top. The
    /// MegaTree's strands are 7" apart at the bottom, its pixels about 1.1"
    /// apart up the strands.
    float pxPerStrandAtBottom = 6.4f;
    /// @brief Where the strands would meet, in pixels up them, or 0 for the
    /// top of the canvas (height), as on the MegaTree. A tree that's nearly a
    /// cylinder (the office tree) has them meet far above its top.
    float apexPx = 0;
    /// @brief How long the background takes to dim before the team comes in,
    /// and to come back up after the sparkles have gone.
    uint32_t dimUs = 1500000;
    /// @brief How bright the background is while the team flies, out of 255.
    uint8_t dimLevel = 32;
    /// @brief How long a sparkle in the trail lasts.
    uint32_t sparkleUs = 2500000;
};

class Flight {
   public:
    /// @brief Columns of the whole team: Rudolph, a strand of harness,
    /// Dasher, two strands of harness, the sleigh.
    static constexpr int kRudolphAt = 0;
    static constexpr int kDasherAt = art::kDeerWidth + 1;
    static constexpr int kSleighAt = kDasherAt + art::kDeerWidth + 2;
    static constexpr int kWidth = kSleighAt + art::kSleighWidth;
    static constexpr int kHeight = art::kSleighHeight;
    /// @brief The harness runs this many cells above the team's feet.
    static constexpr int kHarnessRow = 3;

    explicit Flight(const FlightShape& shape = FlightShape()) : s(shape) {}

    const FlightShape& shape() const { return s; }

    /// @brief How long a whole flight takes: dimming, crossing, the sparkles
    /// fading, and the background coming back.
    int64_t durationUs() const {
        return (int64_t)s.dimUs * 2 + crossingUs() + s.sparkleUs;
    }

    /// @brief How bright the background should be, out of 255, t
    /// microseconds into a flight.
    uint8_t backgroundLevel(int64_t t) const {
        int64_t d = durationUs();
        if (t <= 0 || t >= d) {
            return 255;
        }
        int64_t edge = t < (int64_t)s.dimUs ? t : (t > d - (int64_t)s.dimUs ? d - t : (int64_t)s.dimUs);
        return (uint8_t)(255 - (255 - s.dimLevel) * edge / (int64_t)s.dimUs);
    }

    /// @brief Draws the team t microseconds into a flight.
    /// @param plot called as plot(x, strand, color, alpha) for each pixel the
    /// team covers, alpha out of 255 being how much of the pixel it covers
    /// (paint it over the background by that much). Every x and strand is on
    /// the canvas.
    template <typename Plot>
    void draw(int64_t t, Plot plot) const {
        int64_t inCrossing = t - (int64_t)s.dimUs;
        if (inCrossing < 0 || t >= durationUs()) {
            return;
        }
        float moved = (float)inCrossing / (float)s.usPerStrand;
        //
        // Rudolph's nose (column 0) comes in from the right hand edge.
        float lead = (float)s.strands - moved;
        drawSparkles(moved, plot);
        for (int y = 0; y < s.strands; y++) {
            float u = (float)y - lead;
            if (u <= -1.0f || u >= (float)kWidth) {
                continue;
            }
            int c0 = (int)floorf(u);
            float f = u - (float)c0;
            drawStrand(t, lead, y, c0, 1.0f - f, c0 + 1, f, plot);
        }
        drawGlow(t, lead, plot);
    }

   private:
    FlightShape s;

    int64_t crossingUs() const {
        return (int64_t)(s.strands + kWidth) * s.usPerStrand;
    }

    /// @brief Where the team's feet are at a place across the tree (in
    /// strands, maybe part way between two), in pixels up the strands.
    float feet(float y) const {
        float across = ((float)(s.strands - 1) - y) / (float)(s.strands - 1);
        return s.baseX + s.rise * across +
               s.wave * sinf(6.2831853f * y / s.waveStrands);
    }

    /// @brief Where a column of the team has its feet, with Rudolph's nose
    /// at lead. Each reindeer and the sleigh sit level, at the height of the
    /// path under their middles, so they don't get sheared out of shape on
    /// the climb; the harness between them follows the path.
    float columnFeet(float lead, int col) const {
        if (col >= kSleighAt) {
            return feet(lead + (float)kSleighAt + art::kSleighWidth / 2.0f);
        }
        if (col >= kDasherAt && col < kDasherAt + art::kDeerWidth) {
            return feet(lead + (float)kDasherAt + art::kDeerWidth / 2.0f);
        }
        if (col < kRudolphAt + art::kDeerWidth) {
            return feet(lead + (float)kRudolphAt + art::kDeerWidth / 2.0f);
        }
        return feet(lead + (float)col);
    }

    /// @brief How many pixels up the strand a cell takes, at a height.
    float cellPx(float x) const {
        float apex = s.apexPx > 0 ? s.apexPx : (float)s.height;
        float c = s.pxPerStrandAtBottom * (1.0f - x / apex);
        return c < 1.5f ? 1.5f : c;
    }

    /// @brief The gallop: which way each reindeer's legs are, and how far
    /// up it has bobbed, in pixels. They gallop out of step with each other.
    static bool tucked(int64_t t, int deer) {
        return ((t / 300000) + deer) % 2 == 1;
    }

    /// @brief Rudolph's nose glows brighter and dimmer, about once a second.
    static uint8_t nosePulse(int64_t t) {
        float p = 0.5f + 0.5f * sinf(6.2831853f * (float)(t % 1100000) / 1100000.0f);
        return (uint8_t)(150 + 105 * p);
    }

    /// @brief The letter for one cell of the team, counting rows up from the
    /// team's feet, and how far that column is bobbed up (in pixels).
    char cell(int64_t t, int col, int rowUp, float& bob) const {
        bob = 0;
        if (col < 0 || col >= kWidth || rowUp < 0 || rowUp >= kHeight) {
            return '.';
        }
        char c = '.';
        if (col >= kSleighAt) {
            //
            // The sleigh rides gently up and down.
            bob = 1.2f * sinf(6.2831853f * (float)(t % 2400000) / 2400000.0f);
            c = art::kSleigh[art::kSleighHeight - 1 - rowUp][col - kSleighAt];
        } else {
            int deer = col >= kDasherAt ? 1 : 0;
            int at = deer ? kDasherAt : kRudolphAt;
            int dc = col - at;
            if (dc < art::kDeerWidth && rowUp < art::kDeerHeight) {
                bool b = tucked(t, deer);
                const char* const* rows =
                    deer ? (b ? art::kDasherB : art::kDasherA)
                         : (b ? art::kRudolphB : art::kRudolphA);
                c = rows[art::kDeerHeight - 1 - rowUp][dc];
                // A reindeer rises a little as it gathers its legs in.
                bob = b ? 1.5f : 0.0f;
            }
        }
        //
        // The harness runs along behind everything, from Rudolph's neck to
        // the front of the sleigh.
        if (c == '.' && rowUp == kHarnessRow && col >= kRudolphAt + 2 &&
            col < kSleighAt + 2) {
            c = 'H';
        }
        return c;
    }

    /// @brief One strand: a share a of picture column ca, and b of cb.
    template <typename Plot>
    void drawStrand(int64_t t, float lead, int y, int ca, float a, int cb,
                    float b, Plot plot) const {
        const int cols[2] = {ca, cb};
        const float share[2] = {a, b};
        float base[2], px[2], bob[2];
        int lo = s.height, hi = -1;
        for (int k = 0; k < 2; k++) {
            base[k] = columnFeet(lead, cols[k]);
            px[k] = cellPx(base[k]);
            cell(t, cols[k], 0, bob[k]);
            int l = (int)floorf(base[k]);
            int h = (int)ceilf(base[k] + bob[k] + px[k] * (float)kHeight);
            lo = l < lo ? l : lo;
            hi = h > hi ? h : hi;
        }
        uint8_t nose = nosePulse(t);
        for (int x = lo; x <= hi; x++) {
            if (x < 0 || x >= s.height) {
                continue;
            }
            float r = 0, g = 0, bl = 0, cover = 0;
            for (int k = 0; k < 2; k++) {
                if (share[k] <= 0.0f) {
                    continue;
                }
                float up = ((float)x + 0.5f - base[k] - bob[k]) / px[k];
                if (up < 0) {
                    continue;
                }
                float ignored;
                char ch = cell(t, cols[k], (int)up, ignored);
                Color c;
                if (!art::color(ch, c)) {
                    continue;
                }
                float w = share[k];
                if (ch == 'O') {
                    w = w * (float)nose / 255.0f;
                }
                r += c.r * w;
                g += c.g * w;
                bl += c.b * w;
                cover += w;
            }
            if (cover <= 0.0f) {
                continue;
            }
            Color out = {(uint8_t)(r / cover), (uint8_t)(g / cover),
                         (uint8_t)(bl / cover)};
            plot(x, y, out, (uint8_t)(cover > 1.0f ? 255 : cover * 255.0f));
        }
    }

    /// @brief A soft red glow around Rudolph's nose, on the strands either
    /// side of it.
    template <typename Plot>
    void drawGlow(int64_t t, float lead, Plot plot) const {
        uint8_t nose = nosePulse(t);
        for (int dy = -1; dy <= 1; dy += 2) {
            float at = lead + (float)dy;
            int y0 = (int)floorf(at);
            float f = at - (float)y0;
            for (int k = 0; k < 2; k++) {
                int y = y0 + k;
                float w = k == 0 ? 1.0f - f : f;
                if (y < 0 || y >= s.strands || w <= 0.0f) {
                    continue;
                }
                float base = columnFeet(lead, kRudolphAt);
                float px = cellPx(base);
                float bob = tucked(t, 0) ? 1.5f : 0.0f;
                // The nose is the third cell down from the top of Rudolph.
                float mid = base + bob + px * ((float)(art::kDeerHeight - 3) + 0.5f);
                for (int x = (int)(mid - px); x <= (int)(mid + px); x++) {
                    if (x < 0 || x >= s.height) {
                        continue;
                    }
                    float d = fabsf((float)x - mid) / px;
                    float a = (1.0f - d) * w * 0.6f * (float)nose;
                    if (a > 0.0f) {
                        plot(x, y, Color{255, 0, 0}, (uint8_t)a);
                    }
                }
            }
        }
    }

    static uint32_t hash(uint32_t a) {
        a ^= a >> 16;
        a *= 0x7feb352d;
        a ^= a >> 15;
        a *= 0x846ca68b;
        a ^= a >> 16;
        return a;
    }

    /// @brief The trail: a few sparkles on each strand the back of the sleigh
    /// has passed, around the height of the runners, each twinkling and
    /// fading away.
    template <typename Plot>
    void drawSparkles(float moved, Plot plot) const {
        constexpr int kPerStrand = 5;
        // The back of the sleigh.
        float rear = (float)s.strands - moved + (float)(kWidth - 1);
        for (int y = (int)ceilf(rear); y < s.strands; y++) {
            if (y < 0) {
                continue;
            }
            float ageStrands = (float)y - rear;
            int64_t age = (int64_t)(ageStrands * (float)s.usPerStrand);
            if (age >= (int64_t)s.sparkleUs) {
                continue;
            }
            float fade = 1.0f - (float)age / (float)s.sparkleUs;
            float base = feet((float)y);
            float px = cellPx(base);
            for (int k = 0; k < kPerStrand; k++) {
                uint32_t h = hash((uint32_t)y * 7919u + (uint32_t)k * 104729u);
                // Spread from the runners up to the top of the sleigh, and
                // drifting down slowly as they fade.
                float x = base + px * (float)(h % 600) / 100.0f -
                          (float)age * 4.0f / 1000000.0f;
                float tw = 0.6f + 0.4f * sinf((float)age * 0.000006f +
                                              (float)(h >> 10 & 0xff));
                float a = 255.0f * fade * fade * tw;
                int xi = (int)x;
                if (xi < 0 || xi >= s.height || a < 1.0f) {
                    continue;
                }
                Color c = (h >> 20) % 3 == 0 ? Color{255, 255, 255}
                                             : Color{255, 190, 60};
                plot(xi, y, c, (uint8_t)a);
            }
        }
    }
};

}  // namespace santa

#endif
