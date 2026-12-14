// Draws the office tree's pictures (Santa's face, Santa's flight, the
// greetings, Snake and Tetris) on a computer, at its size, for previews and
// to check they fit. Build and run from the repo root:
//
//   c++ -std=c++17 -O2 -Wall -Wextra -Ishow/include -I../PicoLEDs/include
//       show/test/preview_office.cpp -o /tmp/preview_office
//   /tmp/preview_office ascii face 13000000   # the canvas 13 s in, as text
//   /tmp/preview_office raw face 20 10 > f    # 10 s at 20 fps, 23 x 100 RGB
//
// Scenes: face, santa, greetings, snake, tetris. A raw frame is the canvas,
// strand by strand (y), pixels up each (x), 3 bytes a pixel. The geometry
// and grids are ShowOfficeTree.cpp's, copied: keep them in step.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "6x10_font.h"
#include "ConeGrid.h"
#include "SantaFace.h"
#include "SantaTeam.h"
#include "TreeSnake.h"
#include "TreeText.h"
#include "TreeTetris.h"

static const int STRANDS = 23;
static const int PX = 100;
static const int FRONT = STRANDS / 2;
constexpr float kPxPerStrandAtBottom = 3.14159f * 19.75f / STRANDS / 0.656f;
constexpr float kApexPx = PX * 9.875f / (9.875f - 6.84f);

static uint8_t px[STRANDS][PX][3];
static int outOfBounds = 0;

static void put(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || x >= PX || y < 0 || y >= STRANDS) {
        outOfBounds++;
        return;
    }
    px[y][x][0] = r;
    px[y][x][1] = g;
    px[y][x][2] = b;
}

static void background(uint8_t r, uint8_t g, uint8_t b) {
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < PX; x++) {
            // A few twinkles, so it isn't flat.
            uint32_t h = (uint32_t)(y * 131 + x * 7919) * 2654435761u;
            int k = (h >> 24) < 6 ? 3 : 1;
            px[y][x][0] = (uint8_t)(r * k);
            px[y][x][1] = (uint8_t)(g * k);
            px[y][x][2] = (uint8_t)(b * k);
        }
    }
}

static santaface::Shape faceShape() {
    santaface::Shape s;
    s.strands = STRANDS;
    s.height = (int)kApexPx;
    s.pxPerUnitAtBottom = kPxPerStrandAtBottom;
    s.mid = FRONT + 0.5f;
    s.unitsPerStrand = 2.4f;
    s.chinPx = (PX - 58) / 2;
    return s;
}
static santaface::Face<STRANDS, PX> face(faceShape());

static santa::FlightShape flightShape() {
    santa::FlightShape f;
    f.strands = STRANDS;
    f.height = PX;
    f.apexPx = kApexPx;
    f.pxPerStrandAtBottom = 0.9f * kPxPerStrandAtBottom;
    f.baseX = (PX - 50) / 2.0f;
    f.rise = 12;
    f.wave = 3;
    f.waveStrands = 12;
    return f;
}
static santa::Flight flight(flightShape());

static arcade::ConeGrid::Shape gameGrid(int cols, int rows, float rowPx,
                                        int gapFromPx) {
    arcade::ConeGrid::Shape s;
    s.cols = cols;
    s.rows = rows;
    s.strandsPerCol = 1;
    s.firstStrand = FRONT - cols / 2;
    s.bottomPx = (int)((PX - rows * rowPx) / 2);
    s.gapFromPx = gapFromPx;
    s.height = 100000;
    s.pxPerUnitAtBottom = rowPx;
    return s;
}
static const arcade::ConeGrid snakeGrid(gameGrid(
    arcade::TreeSnake::kCols, arcade::TreeSnake::kRows,
    (PX - 8) / (float)arcade::TreeSnake::kRows, 1000));
static const arcade::ConeGrid tetrisGrid(gameGrid(
    arcade::TreeTetris::kCols, arcade::TreeTetris::kDepth,
    (float)((PX - 6) / arcade::TreeTetris::kDepth), 3));
static arcade::TreeSnake snake;
static arcade::TreeTetris tetris;

struct Greeting {
    const char* text;
    uint8_t r, g, b;
};
static const Greeting kGreetings[] = {
    {"MERRY CHRISTMAS", 255, 0, 0},
    {"HAPPY HOLIDAYS", 0, 255, 0},
};

static void frame(const char* scene, int64_t t) {
    if (!strcmp(scene, "face")) {
        background(0, 8, 45);
        face.draw(t, [](int x, int y, santaface::Color c) {
            put(x, y, c.r, c.g, c.b);
            put(x, (y + STRANDS / 2) % STRANDS, c.r, c.g, c.b);
        });
    } else if (!strcmp(scene, "santa")) {
        uint8_t level = flight.backgroundLevel(t);
        background((uint8_t)(60 * level / 255), (uint8_t)(45 * level / 255),
                   (uint8_t)(8 * level / 255));
        flight.draw(t, [](int x, int y, santa::Color c, int a) {
            if (x < 0 || x >= PX || y < 0 || y >= STRANDS) {
                outOfBounds++;
                return;
            }
            for (int k = 0; k < 3; k++) {
                int v = (&c.r)[k];
                px[y][x][k] = (uint8_t)((px[y][x][k] * (255 - a) + v * a) / 255);
            }
        });
    } else if (!strcmp(scene, "greetings")) {
        background(0, 0, 0);
        const int scale = 4, gap = 6, base = (PX - 7 * scale) / 2;
        int total = 0;
        int starts[2];
        for (int i = 0; i < 2; i++) {
            starts[i] = total;
            total += treetext::width(font_6x10, kGreetings[i].text) + gap;
        }
        int s = (int)((t / 250000) % total);
        for (int i = 0; i < 2; i++) {
            const Greeting& g = kGreetings[i];
            for (int d : {s - starts[i], s - starts[i] + total}) {
                int y = STRANDS - d;
                treetext::draw(font_6x10, g.text, y, base, scale, [&](int x, int yy) {
                    if (yy >= 0 && yy < STRANDS) {
                        put(x, yy, g.r, g.g, g.b);
                    }
                });
            }
        }
    } else {
        bool isTetris = !strcmp(scene, "tetris");
        const arcade::ConeGrid& g = isTetris ? tetrisGrid : snakeGrid;
        background(0, 8, 45);
        for (int y = g.firstStrand(); y <= g.lastStrand(); y++) {
            for (int x = g.rowBottom(0); x < g.topPx(); x++) {
                px[y][x][1] /= 4;
                px[y][x][2] /= 4;
            }
        }
        auto set = [](int x, int y, const arcade::Color& c) { put(x, y, c.r, c.g, c.b); };
        if (isTetris) {
            tetris.advance(t);
            tetris.draw(g, t, set);
        } else {
            snake.advance(t);
            snake.draw(g, t, set);
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s ascii SCENE US | raw SCENE FPS SECONDS\n", argv[0]);
        return 2;
    }
    const char* scene = argv[2];
    snake.start(12345);
    tetris.start(12345);
    if (!strcmp(argv[1], "ascii")) {
        frame(scene, atoll(argv[3]));
        for (int x = PX - 1; x >= 0; x--) {
            printf("%2d ", x);
            for (int y = 0; y < STRANDS; y++) {
                const uint8_t* p = px[y][x];
                int m = p[0] > p[1] ? (p[0] > p[2] ? 0 : 2) : (p[1] > p[2] ? 1 : 2);
                int v = p[0] + p[1] + p[2];
                putchar(v < 60 ? '.' : "RGB"[m]);
            }
            putchar('\n');
        }
        fprintf(stderr, "off canvas: %d\n", outOfBounds);
        return 0;
    }
    int fps = atoi(argv[3]);
    double seconds = argc > 4 ? atof(argv[4]) : 10;
    for (int64_t f = 0; f < (int64_t)(seconds * fps); f++) {
        frame(scene, f * 1000000 / fps);
        fwrite(px, 1, sizeof px, stdout);
    }
    fprintf(stderr, "off canvas: %d\n", outOfBounds);
    return 0;
}
