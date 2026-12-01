// Draws a Santa flight on a computer, for previews and to check the pictures.
// Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -Ishow/include show/test/preview_santa.cpp
//       -o /tmp/preview_santa
//   /tmp/preview_santa ascii 9000000     # the canvas 9 s in, as text
//   /tmp/preview_santa raw 20 > frames   # every frame at 20 fps, 32x200 RGB
//
// The text view is the street's: up is up, strand 1 on the left.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SantaTeam.h"

static const int STRANDS = 32;
static const int HEIGHT = 200;
static uint8_t px[STRANDS][HEIGHT][3];

static void background(uint8_t level) {
    // A plain gold glow, standing in for Starlight.
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < HEIGHT; x++) {
            px[y][x][0] = (uint8_t)(213 * level / 255);
            px[y][x][1] = (uint8_t)(150 * level / 255);
            px[y][x][2] = (uint8_t)(20 * level / 255);
        }
    }
}

static void frame(const santa::Flight& f, int64_t t) {
    background(f.backgroundLevel(t));
    f.draw(t, [](int x, int y, santa::Color c, uint8_t a) {
        uint8_t* p = px[y][x];
        p[0] = (uint8_t)((p[0] * (255 - a) + c.r * a) / 255);
        p[1] = (uint8_t)((p[1] * (255 - a) + c.g * a) / 255);
        p[2] = (uint8_t)((p[2] * (255 - a) + c.b * a) / 255);
    });
}

int main(int argc, char** argv) {
    santa::Flight f;
    if (argc >= 3 && strcmp(argv[1], "ascii") == 0) {
        frame(f, atoll(argv[2]));
        for (int x = HEIGHT - 1; x >= 0; x--) {
            for (int y = 0; y < STRANDS; y++) {
                uint8_t* p = px[y][x];
                char c = '.';
                if (p[0] > 200 && p[1] > 200 && p[2] > 200) c = 'W';
                else if (p[0] > 180 && p[1] < 40) c = 'R';
                else if (p[1] > 120 && p[0] < 60) c = 'E';
                else if (p[0] > 200 && p[1] > 140) c = 'G';
                else if (p[0] > 100 && p[1] < 90 && p[0] - p[1] > 60) c = 'N';
                printf("%c", c);
            }
            printf(" %3d\n", x);
        }
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "raw") == 0) {
        int fps = atoi(argv[2]);
        int64_t step = 1000000 / fps;
        for (int64_t t = 0; t < f.durationUs() + 500000; t += step) {
            frame(f, t);
            fwrite(px, sizeof(px), 1, stdout);
        }
        fprintf(stderr, "%lld us, %lld frames\n", (long long)f.durationUs(),
                (long long)((f.durationUs() + 500000) / step));
        return 0;
    }
    fprintf(stderr, "usage: %s ascii <us> | raw <fps>\n", argv[0]);
    return 1;
}
