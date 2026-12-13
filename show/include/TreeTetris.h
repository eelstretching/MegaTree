#ifndef TREE_TETRIS_H
#define TREE_TETRIS_H

#pragma once

// Tetris playing itself, the right way up, on a ConeGrid on the MegaTree: a
// well 10 cells across (three strands each, strands 2 to 31, with the two
// outside strands as its walls) and 20 deep, every cell square from the
// street, so the pieces grow as they fall down the cone. Ported from the
// office sign's sideways screensaver (eelstretching/OfficeSign
// firmware/savers).
//
// For each new piece the AI tries every rotation and position and picks the
// best by Yiyuan Lee's four weights (2013: low stack, few holes, flat top,
// clear lines), then turns and slides the piece there as it falls. Full
// lines flash white and go; game over fades out and starts again. The pieces
// are in Christmas colors.
//
// It goes by the time since the scene started (advance()), so it's in the
// same place at any frame rate and after a reboot. Plain C++ with no Pico
// dependencies, so show/test can play it on a computer.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ConeGrid.h"

namespace arcade {

class TreeTetris {
   public:
    static constexpr int kCols = 10;
    static constexpr int kDepth = 20;
    /// @brief Calm: a piece falls one row in this long, and the AI turns or
    /// slides it one step in kMoveUs.
    static constexpr int64_t kFallUs = 260000;
    static constexpr int64_t kMoveUs = 150000;
    static constexpr int64_t kClearUs = 600000;
    static constexpr int64_t kOverUs = 2500000;
    static constexpr int64_t kRestUs = 500000;

    static ConeGrid::Shape shape() {
        ConeGrid::Shape s;
        s.firstStrand = 1;
        s.strandsPerCol = 3;
        s.cols = kCols;
        s.rows = kDepth;
        s.gapFromPx = 4;
        return s;
    }

    /// @brief The walls' color.
    static constexpr Color kWall = {45, 32, 6};

    void start(uint32_t seed) {
        rng.seed(seed);
        newGame(0);
    }

    /// @brief Plays everything due up to t (the time since start()).
    void advance(int64_t t) {
        while (true) {
            if (over) {
                int64_t again = overAt + kOverUs + kRestUs;
                if (t < again) {
                    return;
                }
                newGame(again);
                continue;
            }
            if (clearing) {
                int64_t done = clearAt + kClearUs;
                if (t < done) {
                    return;
                }
                clearing = false;
                removeFullLines();
                spawn(done);
                continue;
            }
            int64_t next = nextMoveAt < nextFallAt ? nextMoveAt : nextFallAt;
            if (t < next) {
                return;
            }
            if (nextMoveAt <= nextFallAt) {
                nextMoveAt += kMoveUs;
                if (rot != targetRot && fits(type, rot + 1, pc, pd)) {
                    rot = (rot + 1) & 3;
                } else if (pc < targetC && fits(type, rot, pc + 1, pd)) {
                    pc++;
                } else if (pc > targetC && fits(type, rot, pc - 1, pd)) {
                    pc--;
                }
            } else {
                int64_t at = nextFallAt;
                nextFallAt += kFallUs;
                if (fits(type, rot, pc, pd + 1)) {
                    pd++;
                } else {
                    lock(at);
                }
            }
        }
    }

    /// @brief Draws the walls, the stack and the falling piece at t.
    template <typename Set>
    void draw(const ConeGrid& grid, int64_t t, Set setPixel) const {
        int fade = 255;
        if (over) {
            int64_t into = t - overAt;
            fade = into >= kOverUs ? 0 : (int)(255 - 255 * into / kOverUs);
        }
        //
        // The walls: the strand either side of the well, its full height.
        Color wall = kWall;
        for (int x = grid.rowBottom(0); x < grid.topPx(); x++) {
            setPixel(x, grid.firstStrand() - 1, wall);
            setPixel(x, grid.lastStrand() + 1, wall);
        }
        if (fade == 0) {
            return;
        }
        bool flashOn = clearing && ((t - clearAt) / 150000) % 2 == 0;
        for (int d = 0; d < kDepth; d++) {
            for (int c = 0; c < kCols; c++) {
                if (!board[d][c]) {
                    continue;
                }
                Color col = clearing && full[d] && flashOn ? Color{255, 255, 255}
                                                           : kColors[board[d][c] - 1];
                grid.fill(c, kDepth - 1 - d, scale(col, fade), setPixel);
            }
        }
        if (!over && !clearing) {
            const Cell* s = shape(type, rot);
            for (int i = 0; i < 4; i++) {
                if (pd + s[i].d >= 0) {
                    grid.fill(pc + s[i].c, kDepth - 1 - (pd + s[i].d), kColors[type],
                              setPixel);
                }
            }
        }
    }

    int lines() const { return linesThisGame; }
    int games() const { return gamesPlayed; }
    bool isOver() const { return over; }

   private:
    struct Cell {
        int8_t c, d;
    };

    /// @brief The seven pieces' colors: I O T S Z J L.
    static constexpr Color kColors[7] = {
        {120, 170, 255},  // I: ice blue
        {230, 160, 10},   // O: gold
        {140, 0, 230},    // T: purple (Lisa's favorite)
        {0, 190, 20},     // S: green
        {230, 0, 0},      // Z: red
        {200, 200, 210},  // J: snow white
        {255, 70, 40},    // L: coral red
    };

    Random rng;
    uint8_t board[kDepth][kCols] = {};  // 0 empty, else piece type + 1.
    uint8_t trial[kDepth][kCols] = {};  // The AI's scratch.
    bool full[kDepth] = {};
    int type = 0, rot = 0, pc = 0, pd = 0;  // The falling piece.
    int targetRot = 0, targetC = 0;
    int64_t nextFallAt = 0, nextMoveAt = 0;
    bool clearing = false;
    int64_t clearAt = 0;
    bool over = false;
    int64_t overAt = 0;
    uint32_t bag = 0;  // Piece types left in this bag of seven.
    int linesThisGame = 0;
    int gamesPlayed = 0;

    static const Cell* shape(int type, int rot) {
        // The pieces as (across, down) in their first rotation; the rest are
        // quarter turns of it, moved back into the corner.
        static const int8_t kBase[7][4][2] = {
            {{0, 1}, {1, 1}, {2, 1}, {3, 1}},  // I
            {{1, 0}, {2, 0}, {1, 1}, {2, 1}},  // O
            {{0, 1}, {1, 1}, {2, 1}, {1, 0}},  // T
            {{1, 0}, {2, 0}, {0, 1}, {1, 1}},  // S
            {{0, 0}, {1, 0}, {1, 1}, {2, 1}},  // Z
            {{0, 0}, {0, 1}, {1, 1}, {2, 1}},  // J
            {{2, 0}, {0, 1}, {1, 1}, {2, 1}},  // L
        };
        static Cell rots[7][4][4];
        static bool made = false;
        if (!made) {
            for (int t = 0; t < 7; t++) {
                for (int i = 0; i < 4; i++) {
                    rots[t][0][i] = {kBase[t][i][0], kBase[t][i][1]};
                }
                for (int r = 1; r < 4; r++) {
                    int minC = 99, minD = 99;
                    Cell tmp[4];
                    for (int i = 0; i < 4; i++) {
                        const Cell& p = rots[t][r - 1][i];
                        tmp[i] = {p.d, (int8_t)(3 - p.c)};
                        minC = tmp[i].c < minC ? tmp[i].c : minC;
                        minD = tmp[i].d < minD ? tmp[i].d : minD;
                    }
                    for (int i = 0; i < 4; i++) {
                        rots[t][r][i] = {(int8_t)(tmp[i].c - minC),
                                         (int8_t)(tmp[i].d - minD)};
                    }
                }
            }
            made = true;
        }
        return rots[type][rot & 3];
    }

    bool fits(int t, int r, int c, int d) const {
        const Cell* s = shape(t, r);
        for (int i = 0; i < 4; i++) {
            int cc = c + s[i].c, dd = d + s[i].d;
            if (cc < 0 || cc >= kCols || dd >= kDepth) {
                return false;
            }
            if (dd >= 0 && board[dd][cc]) {
                return false;
            }
        }
        return true;
    }

    static void place(uint8_t b[kDepth][kCols], int t, int r, int c, int d) {
        const Cell* s = shape(t, r);
        for (int i = 0; i < 4; i++) {
            int dd = d + s[i].d;
            if (dd >= 0) {
                b[dd][c + s[i].c] = (uint8_t)(t + 1);
            }
        }
    }

    /// @brief Scores a board (higher is better) with Yiyuan Lee's weights
    /// (times 1000), taking out its full lines first.
    static int score(uint8_t b[kDepth][kCols]) {
        int lines = 0;
        for (int d = kDepth - 1; d >= 0; d--) {
            bool isFull = true;
            for (int c = 0; c < kCols && isFull; c++) {
                isFull = b[d][c] != 0;
            }
            if (isFull) {
                lines++;
                memmove(b[1], b[0], (size_t)d * kCols);
                memset(b[0], 0, kCols);
                d++;
            }
        }
        int heights[kCols];
        int holes = 0;
        for (int c = 0; c < kCols; c++) {
            heights[c] = 0;
            bool seen = false;
            for (int d = 0; d < kDepth; d++) {
                if (b[d][c]) {
                    if (!seen) {
                        heights[c] = kDepth - d;
                        seen = true;
                    }
                } else if (seen) {
                    holes++;
                }
            }
        }
        int agg = 0, bump = 0;
        for (int c = 0; c < kCols; c++) {
            agg += heights[c];
            if (c > 0) {
                bump += abs(heights[c] - heights[c - 1]);
            }
        }
        return -510 * agg + 761 * lines - 357 * holes - 184 * bump;
    }

    void plan() {
        int best = -0x7fffffff;
        targetRot = rot;
        targetC = pc;
        for (int r = 0; r < 4; r++) {
            for (int c = -3; c < kCols; c++) {
                if (!fits(type, r, c, pd)) {
                    continue;
                }
                int d = pd;
                while (fits(type, r, c, d + 1)) {
                    d++;
                }
                memcpy(trial, board, sizeof board);
                place(trial, type, r, c, d);
                int s = score(trial);
                if (s > best) {
                    best = s;
                    targetRot = r;
                    targetC = c;
                }
            }
        }
    }

    void newGame(int64_t at) {
        memset(board, 0, sizeof board);
        over = false;
        clearing = false;
        bag = 0;
        linesThisGame = 0;
        spawn(at);
    }

    void spawn(int64_t at) {
        if (bag == 0) {
            bag = 0x7f;  // A fresh bag of all seven, so no long droughts.
        }
        int pick;
        do {
            pick = (int)rng.below(7);
        } while (!(bag & (1u << pick)));
        bag &= ~(1u << pick);
        type = pick;
        rot = 0;
        pc = 3;
        pd = -1;  // Comes in from above the top.
        nextFallAt = at + kFallUs;
        nextMoveAt = at + kMoveUs;
        if (!fits(type, rot, pc, pd + 1)) {
            over = true;
            overAt = at;
            gamesPlayed++;
            return;
        }
        plan();
    }

    void lock(int64_t at) {
        const Cell* s = shape(type, rot);
        for (int i = 0; i < 4; i++) {
            if (pd + s[i].d < 0) {
                // Stuck out of the top of the well: game over.
                place(board, type, rot, pc, pd);
                over = true;
                overAt = at;
                gamesPlayed++;
                return;
            }
        }
        place(board, type, rot, pc, pd);
        bool any = false;
        for (int d = 0; d < kDepth; d++) {
            full[d] = true;
            for (int c = 0; c < kCols && full[d]; c++) {
                full[d] = board[d][c] != 0;
            }
            any |= full[d];
        }
        if (any) {
            clearing = true;
            clearAt = at;
        } else {
            spawn(at);
        }
    }

    void removeFullLines() {
        for (int d = 0; d < kDepth; d++) {
            if (full[d]) {
                memmove(board[1], board[0], (size_t)d * kCols);
                memset(board[0], 0, kCols);
                full[d] = false;
                linesThisGame++;
            }
        }
    }
};

}  // namespace arcade

#endif
