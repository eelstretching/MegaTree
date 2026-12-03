// Draws the Citgo sign scene on a computer, for previews and to check the
// layout. Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -Ishow/include show/test/preview_citgo.cpp
//       -o /tmp/preview_citgo
//   /tmp/preview_citgo ascii 5000000     # the canvas 5 s in, as text
//   /tmp/preview_citgo raw 20 13 > frames # 13 s at 20 fps, 32x200 RGB
//
// The text view is the street's: up is up, strand 1 on the left. The green
// and the twinkles here are a stand-in for the show's TwinkleFox.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "CitgoSign.h"

static const int STRANDS = 32;
static const int HEIGHT = 200;
static uint8_t px[STRANDS][HEIGHT][3];

static uint32_t hash(uint32_t a) {
    a ^= a >> 16;
    a *= 0x7feb352d;
    a ^= a >> 15;
    a *= 0x846ca68b;
    a ^= a >> 16;
    return a;
}

static void background(int64_t t) {
    // Green, with about one pixel in 12 twinkling warm white, gold or red.
    static const uint8_t twinkle[3][3] = {
        {255, 190, 110}, {213, 181, 52}, {230, 20, 10}};
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < HEIGHT; x++) {
            uint32_t h = hash((uint32_t)(y * HEIGHT + x) * 2654435761u);
            uint8_t* p = px[y][x];
            p[0] = 0;
            p[1] = 90;
            p[2] = 15;
            if (h % 12 != 0) {
                continue;
            }
            float period = 2.0f + (float)(h >> 8 & 0xff) / 128.0f;
            float phase = fmodf((float)t / 1e6f / period + (float)(h >> 16 & 0xff) / 256.0f, 1.0f);
            float a = phase < 0.33f ? phase / 0.33f : (1.0f - phase) / 0.67f;
            const uint8_t* c = twinkle[(h >> 4) % 3];
            for (int i = 0; i < 3; i++) {
                p[i] = (uint8_t)(p[i] * (1 - a) + c[i] * a);
            }
        }
    }
}

static citgo::Sign<STRANDS, HEIGHT> sign;

static void frame(int64_t t) {
    background(t);
    sign.draw(t, [](int x, int y, citgo::Color c) {
        px[y][x][0] = c.r;
        px[y][x][1] = c.g;
        px[y][x][2] = c.b;
    });
}

int main(int argc, char** argv) {
    if (argc >= 3 && strcmp(argv[1], "ascii") == 0) {
        int64_t t = atoll(argv[2]);
        frame(t);
        for (int x = HEIGHT - 1; x >= 0; x--) {
            for (int y = 0; y < STRANDS; y++) {
                char c = '.';
                switch (sign.part(x, y)) {
                    case citgo::PANEL: c = ' '; break;
                    case citgo::LETTER: c = 'B'; break;
                    case citgo::TUBE_INNER:
                    case citgo::TUBE_OUTER: c = px[y][x][0] > 150 ? 'R' : 'r'; break;
                    default: break;
                }
                printf("%c", c);
            }
            printf(" %3d\n", x);
        }
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "raw") == 0) {
        int fps = atoi(argv[2]);
        int64_t step = 1000000 / fps;
        int64_t end = (int64_t)atoi(argv[3]) * 1000000;
        for (int64_t t = 0; t < end; t += step) {
            frame(t);
            fwrite(px, sizeof(px), 1, stdout);
        }
        return 0;
    }
    fprintf(stderr, "usage: %s ascii <us> | raw <fps> <seconds>\n", argv[0]);
    return 1;
}
