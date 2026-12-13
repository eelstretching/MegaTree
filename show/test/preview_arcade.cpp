// Plays the MegaTree's Snake and Tetris on a computer: checks them, and
// draws frames for previews. Build and run from the repo root:
//
//   c++ -std=c++17 -O2 -Wall -Wextra -Ishow/include show/test/preview_arcade.cpp
//       -o /tmp/preview_arcade
//   /tmp/preview_arcade check                 # 200 Candy canes of each game
//   /tmp/preview_arcade grid                  # where the rows fall on the cone
//   /tmp/preview_arcade ascii tetris 60000000 # the canvas 60 s in, as text
//   /tmp/preview_arcade raw snake 20 120 > f  # 120 s at 20 fps, 32x200 RGB
//
// The text view is the street's: up is up, strand 1 on the left. The night
// blue here stands in for the show's snowy TwinkleFox.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ConeGrid.h"
#include "ShowSchedule.h"
#include "TreeSnake.h"
#include "TreeTetris.h"

using namespace arcade;

static const int STRANDS = 32;
static const int HEIGHT = 200;
static uint8_t px[STRANDS][HEIGHT][3];
static int outOfBounds = 0;

static TreeSnake snake;
static TreeTetris tetris;
static const ConeGrid snakeGrid(TreeSnake::shape());
static const ConeGrid tetrisGrid(TreeTetris::shape());

static void set(int x, int y, const Color& c) {
    if (x < 0 || x >= HEIGHT || y < 0 || y >= STRANDS) {
        outOfBounds++;
        return;
    }
    px[y][x][0] = c.r;
    px[y][x][1] = c.g;
    px[y][x][2] = c.b;
}

static void frame(bool isTetris, int64_t t) {
    const ConeGrid& g = isTetris ? tetrisGrid : snakeGrid;
    for (int y = 0; y < STRANDS; y++) {
        for (int x = 0; x < HEIGHT; x++) {
            bool field = y >= g.firstStrand() && y <= g.lastStrand() &&
                         x >= g.rowBottom(0) && x < g.topPx();
            px[y][x][0] = 0;
            px[y][x][1] = field ? 2 : 8;
            px[y][x][2] = field ? 11 : 45;
        }
    }
    if (isTetris) {
        tetris.advance(t);
        tetris.draw(g, t, set);
    } else {
        snake.advance(t);
        snake.draw(g, t, set);
    }
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "check";
    if (strcmp(mode, "grid") == 0) {
        for (int k = 0; k < 2; k++) {
            const ConeGrid& g = k ? tetrisGrid : snakeGrid;
            printf("%s: strands %d-%d, rows (bottom px, height):", k ? "Tetris" : "Snake",
                   g.firstStrand() + 1, g.lastStrand() + 1);
            for (int r = 0; r < g.rows(); r++) {
                printf(" %d:%d", g.rowBottom(r), g.rowHeight(r));
            }
            printf(" top %d\n", g.topPx());
        }
        return 0;
    }
    if (strcmp(mode, "check") == 0) {
        // 200 Candy canes (2 minutes each) of each game, from different
        // seeds, at 40 fps: nothing drawn off the canvas, and how they did.
        clock_t c0 = clock();
        int snakeMax = 0, snakeSum = 0, snakeOver = 0;
        int linesSum = 0, linesMax = 0, tetrisOver = 0;
        for (int seed = 1; seed <= 200; seed++) {
            snake.start(seed);
            tetris.start(seed);
            for (int64_t t = 0; t <= 120000000; t += 25000) {
                frame(false, t);
                frame(true, t);
            }
            snakeSum += snake.length();
            snakeMax = snake.length() > snakeMax ? snake.length() : snakeMax;
            snakeOver += snake.games();
            linesSum += tetris.lines();
            linesMax = tetris.lines() > linesMax ? tetris.lines() : linesMax;
            tetrisOver += tetris.games();
        }
        printf("Snake: length after 2 min avg %d max %d, games ended %d in 200\n",
               snakeSum / 200, snakeMax, snakeOver);
        printf("Tetris: lines in 2 min avg %.1f max %d, games over %d in 200\n",
               linesSum / 200.0, linesMax, tetrisOver);
        // Catching up a whole scene in one go (a reboot near the end).
        clock_t c1 = clock();
        snake.start(7);
        snake.advance(120000000);
        tetris.start(7);
        tetris.advance(120000000);
        printf("Catch-up of 2 min, both games: %.1f ms here\n",
               1000.0 * (clock() - c1) / CLOCKS_PER_SEC);
        // How often the schedule picks a game.
        int picks[3] = {};
        for (int64_t s = 0; s < 3000; s++) {
            picks[show::arcadeGame((1796000000 + s * 1440) * 1000000ll)]++;
        }
        printf("Schedule over 3000 Candy canes: plain %d, Snake %d, Tetris %d\n",
               picks[0], picks[1], picks[2]);
        printf("Drawn off the canvas: %d (%.1f s total)\n", outOfBounds,
               (double)(clock() - c0) / CLOCKS_PER_SEC);
        return outOfBounds == 0 ? 0 : 1;
    }
    if (argc >= 4 && strcmp(mode, "ascii") == 0) {
        bool isTetris = strcmp(argv[2], "tetris") == 0;
        int64_t t = atoll(argv[3]);
        if (isTetris) {
            tetris.start(1);
        } else {
            snake.start(1);
        }
        frame(isTetris, t);
        for (int x = HEIGHT - 1; x >= 0; x--) {
            for (int y = 0; y < STRANDS; y++) {
                uint8_t* p = px[y][x];
                printf("%c", p[0] > 60 ? (p[1] > 60 ? 'Y' : 'R')
                             : p[1] > 60 ? 'G'
                             : p[2] > 60 ? 'B'
                             : p[0] > 20 ? 'w'
                                         : '.');
            }
            printf(" %3d\n", x);
        }
        return 0;
    }
    if (argc >= 5 && strcmp(mode, "raw") == 0) {
        bool isTetris = strcmp(argv[2], "tetris") == 0;
        int fps = atoi(argv[3]);
        int seconds = atoi(argv[4]);
        if (isTetris) {
            tetris.start(1);
        } else {
            snake.start(1);
        }
        for (int f = 0; f < fps * seconds; f++) {
            frame(isTetris, (int64_t)f * 1000000 / fps);
            fwrite(px, sizeof px, 1, stdout);
        }
        return 0;
    }
    fprintf(stderr, "usage: see the top of preview_arcade.cpp\n");
    return 2;
}
