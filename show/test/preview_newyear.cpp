// Draws the MegaTree's New Year's Eve countdown on a computer, for previews
// and to check it. Build and run from the repo root:
//
//   c++ -std=c++17 -O2 -Wall -Wextra -Ishow/include show/test/preview_newyear.cpp
//       -o /tmp/preview_newyear
//   /tmp/preview_newyear check          # checks the countdown and the digits
//   /tmp/preview_newyear ascii 7.5      # the tree 7.5 s before midnight
//   /tmp/preview_newyear raw 20 70 -5 > frames   # 70 s to 5 s after, 20 fps,
//                                                # 32x200 RGB frames
//
// The text view is the street's: up is up, strand 1 on the left. The twinkles
// are a stand-in for the show's TwinkleFox, and after midnight there's only
// the year (the fireworks are PicoLEDs' Fireworks2D, on the Pico).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "NewYearArt.h"
#include "ShowSchedule.h"
#include "TreeBottoms.h"

using namespace newyear;

static const int STRANDS = 32;
static const int HEIGHT = 200;
static Color px[STRANDS][HEIGHT];
static Countdown<STRANDS, HEIGHT> countdown(kTreeBottom);
static Street<STRANDS, HEIGHT> street;
using TreeCountdown = Countdown<STRANDS, HEIGHT>;

static uint32_t hash(uint32_t a) {
    a ^= a >> 16;
    a *= 0x7feb352d;
    a ^= a >> 15;
    a *= 0x846ca68b;
    a ^= a >> 16;
    return a;
}

/// @brief Twinkles: about one pixel in `every` lit, in one of the colors.
static void twinkles(double t, int every, const Color* colors, int n,
                     float speed) {
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < HEIGHT; x++) {
            uint32_t h = hash((uint32_t)(y * HEIGHT + x) * 2654435761u);
            px[y][x] = Color{0, 0, 0};
            if ((int)(h % every) != 0) {
                continue;
            }
            float period = (2.0f + (float)(h >> 8 & 0xff) / 128.0f) / speed;
            float phase = fmodf((float)t / period + (float)(h >> 16 & 0xff) / 256.0f, 1.0f);
            float a = phase < 0.33f ? phase / 0.33f : (1.0f - phase) / 0.67f;
            px[y][x] = mix(Color{0, 0, 0}, colors[(h >> 4) % n], (int)(a * 255));
        }
    }
}

static void digits(const char* text, float height, Color c, int alpha) {
    Digits::draw(street, text, kTextAcross, kTextUp, height,
                 [&](int x, int s, int coverage) {
                     px[s][x] = mix(px[s][x], c, coverage * alpha / 255);
                 });
}

static const Color kWarm[] = {{255, 228, 45}, {213, 181, 52}, {255, 240, 208}};
static const Color kParty[] = {{255, 0, 0}, {0, 200, 0}, {255, 255, 255},
                               {255, 140, 0}, {0, 60, 255}};
static const Color kDigitColors[] = {
    {255, 200, 40}, {255, 20, 20}, {28, 191, 38}, {255, 252, 245}, {40, 80, 255}};

static void frame(double s) {
    Phase p = phaseFor(s, countdown.total(), (double)show::kNewYearCelebrateSeconds);
    char text[8];
    switch (p) {
        case BEFORE:
        case COUNTDOWN: {
            twinkles(100000 - s, 3, kWarm, 3, 1.0f);
            int glow = Countdown<STRANDS, HEIGHT>::glowLevel(s);
            countdown.each([&](int x, int strand, int i) {
                int level = Countdown<STRANDS, HEIGHT>::level(i, s);
                if (level == 0) {
                    px[strand][x] = Color{0, 0, 0};
                } else if (level < 0) {
                    px[strand][x] = mix(Color{0, 0, 0}, kWarm[0], glow);
                }
            });
            break;
        }
        case FINAL_MINUTE: {
            twinkles(100000 - s, 1, kParty, 5, 3.0f);
            float frac = (float)(s - floor(s));
            int level = (int)(90 + 165 * frac);
            for (auto& strand : px) {
                for (auto& c : strand) {
                    c = mix(Color{0, 0, 0}, c, level);
                }
            }
            snprintf(text, sizeof text, "%d", (int)ceil(s));
            digits(text, fitHeight(text, kMinuteHeight), Color{255, 252, 245}, 230);
            break;
        }
        case FINAL_TEN: {
            memset(px, 0, sizeof px);
            int d = (int)ceil(s);
            float t = (float)(d - s);
            snprintf(text, sizeof text, "%d", d);
            float to = fitHeight(text, kZoomTo);
            float a = t / 0.1f > 1 ? 1 : t / 0.1f;
            if (t > 0.75f) {
                a *= (1.0f - t) / 0.25f;
            }
            digits(text, kZoomFrom + (to - kZoomFrom) * t, kDigitColors[d % 5],
                   (int)(a * 255));
            break;
        }
        case CELEBRATE:
        case AFTER: {
            memset(px, 0, sizeof px);
            float since = (float)-s;
            if (since < 60) {
                int shimmer = (int)(127 + 127 * sinf(since * 6));
                digits("2027", fitHeight("2027", 20),
                       mix(Color{255, 190, 30}, Color{255, 255, 255}, shimmer / 2), 255);
            }
            if (since < 0.5f) {
                int flash = (int)(255 * (1 - since / 0.5f));
                for (auto& strand : px) {
                    for (auto& c : strand) {
                        c = mix(c, Color{255, 255, 255}, flash);
                    }
                }
            }
            break;
        }
    }
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < HEIGHT && !countdown.aboveGround(x, y); x++) {
            px[y][x] = Color{0, 0, 0};
        }
    }
}

static int failures = 0;
#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                              \
        }                                                            \
    } while (0)

/// @brief The strands and pixels some text lights, as a box.
static void bounds(const char* text, float height, int& s0, int& s1, int& x0,
                   int& x1) {
    s0 = x0 = 1000;
    s1 = x1 = -1;
    Digits::draw(street, text, kTextAcross, kTextUp, height,
                 [&](int x, int s, int coverage) {
                     if (coverage < 128) {
                         return;
                     }
                     s0 = s < s0 ? s : s0;
                     s1 = s > s1 ? s : s1;
                     x0 = x < x0 ? x : x0;
                     x1 = x > x1 ? x : x1;
                 });
}

static int check() {
    int ground = 0;
    for (int s = 0; s < STRANDS; s++) {
        ground += kTreeBottom[s];
    }
    CHECK(countdown.total() == STRANDS * HEIGHT - ground);
    printf("Countdown: %d s (%d:%02d:%02d), starts at %d:%02d:%02d pm\n",
           countdown.total(), countdown.total() / 3600, countdown.total() / 60 % 60,
           countdown.total() % 60, (86400 - countdown.total()) / 3600 - 12,
           (86400 - countdown.total()) / 60 % 60, (86400 - countdown.total()) % 60);

    // Every pixel off the ground has a number, each once, and the top goes
    // first: a higher pixel always has a higher number.
    static int seen[STRANDS * HEIGHT];
    int lastX = -1, lastI = -1;
    bool ordered = true;
    countdown.each([&](int x, int, int i) {
        seen[i]++;
        if (x < lastX || i != lastI + 1) {
            ordered = false;
        }
        lastX = x;
        lastI = i;
    });
    CHECK(ordered);
    for (int i = 0; i < countdown.total(); i++) {
        CHECK(seen[i] == 1);
    }

    // A minute out, the bottom 60 pixels are lit; at 60.5 s, number 60 is
    // going out.
    CHECK(TreeCountdown::level(59, 60.5) == 255);
    CHECK(TreeCountdown::level(59, 60.0) == -1);
    CHECK(TreeCountdown::level(60, 60.0) == 0);
    CHECK(TreeCountdown::level(60, 60.5) == -1);
    CHECK(phaseFor(countdown.total() + 1, countdown.total(), 900) == BEFORE);
    CHECK(phaseFor(61, countdown.total(), 900) == COUNTDOWN);
    CHECK(phaseFor(60, countdown.total(), 900) == FINAL_MINUTE);
    CHECK(phaseFor(10, countdown.total(), 900) == FINAL_TEN);
    CHECK(phaseFor(0, countdown.total(), 900) == CELEBRATE);
    CHECK(phaseFor(-900, countdown.total(), 900) == AFTER);

    // Street units round trip.
    for (float u = 0; u < 60; u += 7.3f) {
        CHECK(fabsf(street.unitsAt(street.pxAt(u)) - u) < 0.01f);
    }

    // The digits fit on the tree, above the ground, and high enough up.
    struct Case {
        const char* text;
        float height;
    } cases[] = {{"59", kMinuteHeight}, {"10", kZoomTo}, {"9", kZoomTo},
                 {"1", kZoomFrom}, {"2027", 20}};
    for (const Case& c : cases) {
        int s0, s1, x0, x1;
        float h = fitHeight(c.text, c.height);
        bounds(c.text, h, s0, s1, x0, x1);
        printf("  \"%s\" %.1f units: strands %d-%d, pixels %d-%d\n", c.text, h,
               s0 + 1, s1 + 1, x0, x1);
        CHECK(s0 >= 0 && s1 < STRANDS && s1 > s0);
        CHECK(x0 >= 25 && x1 < HEIGHT);
    }
    if (failures == 0) {
        printf("All New Year checks passed\n");
        return 0;
    }
    printf("%d failures\n", failures);
    return 1;
}

int main(int argc, char** argv) {
    if (argc >= 2 && strcmp(argv[1], "check") == 0) {
        return check();
    }
    if (argc >= 3 && strcmp(argv[1], "ascii") == 0) {
        frame(atof(argv[2]));
        for (int x = HEIGHT - 1; x >= 0; x--) {
            for (int y = 0; y < STRANDS; y++) {
                const Color& c = px[y][x];
                int v = c.r + c.g + c.b;
                printf("%c", v == 0 ? '.' : v < 200 ? ':' : v < 450 ? 'o' : '#');
            }
            printf(" %3d\n", x);
        }
        return 0;
    }
    if (argc >= 5 && strcmp(argv[1], "raw") == 0) {
        int fps = atoi(argv[2]);
        double from = atof(argv[3]);
        double to = atof(argv[4]);
        for (double s = from; s > to; s -= 1.0 / fps) {
            frame(s);
            fwrite(px, sizeof(px), 1, stdout);
        }
        return 0;
    }
    fprintf(stderr,
            "usage: %s check | ascii <seconds to midnight> | raw <fps> <from s> <to s>\n",
            argv[0]);
    return 1;
}
