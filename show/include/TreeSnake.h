#ifndef TREE_SNAKE_H
#define TREE_SNAKE_H

#pragma once

// Snake that plays itself, on a ConeGrid on the MegaTree: 16 columns of two
// strands by 28 rows, every cell square from the street. Ported from the
// office sign's screensaver (eelstretching/OfficeSign firmware/savers).
//
// The snake hunts the food (a red and gold ornament) by the shortest path,
// but only takes it if it could still reach its own tail afterwards;
// otherwise it follows its tail the long way round to buy time, and failing
// that takes whichever move leaves it the most room. When it's stuck (or has
// gone round in circles a long time) it fades and starts again.
//
// It goes by the time since the scene started (advance()), one move every
// kMoveUs, so it's in the same place at any frame rate and after a reboot.
// Plain C++ with no Pico dependencies, so show/test can play it on a
// computer. About 6 KB: keep one somewhere static, not on the stack.

#include <stdint.h>
#include <string.h>

#include "ConeGrid.h"

namespace arcade {

class TreeSnake {
   public:
    static constexpr int kCols = 16;
    static constexpr int kRows = 28;
    static constexpr int kCells = kCols * kRows;
    /// @brief A calm pace for something this big: six moves a second.
    static constexpr int64_t kMoveUs = 1000000 / 6;
    /// @brief How long the snake fades out for when a game ends, then a beat
    /// of nothing before the next.
    static constexpr int64_t kOverUs = 2000000;
    static constexpr int64_t kRestUs = 500000;

    static ConeGrid::Shape shape() {
        ConeGrid::Shape s;
        s.firstStrand = 0;
        s.strandsPerCol = 2;
        s.cols = kCols;
        s.rows = kRows;
        return s;
    }

    /// @brief A new game.
    /// @param seed where the food goes
    void start(uint32_t seed) {
        rng.seed(seed);
        reset(0);
    }

    /// @brief Plays every move due up to t (the time since start()).
    void advance(int64_t t) {
        while (true) {
            if (over) {
                int64_t again = overAt + kOverUs + kRestUs;
                if (t < again) {
                    return;
                }
                reset(again);
                continue;
            }
            if (t < nextMoveAt) {
                return;
            }
            int64_t at = nextMoveAt;
            nextMoveAt += kMoveUs;
            int next = chooseMove();
            if (next < 0) {
                endGame(at, false);
                continue;
            }
            move(next, at);
            if (!over && movesSinceFood > 3 * kCells) {
                // Going round in circles with no safe way to the food: call
                // it a game (a good one: it's long by then).
                endGame(at, true);
            }
        }
    }

    /// @brief Draws the snake and the food at t.
    template <typename Set>
    void draw(const ConeGrid& grid, int64_t t, Set setPixel) const {
        int fade = 255;
        if (over) {
            int64_t into = t - overAt;
            fade = into >= kOverUs ? 0 : (int)(255 - 255 * into / kOverUs);
            if (fade == 0) {
                return;
            }
        }
        if (food >= 0 && !over) {
            // An ornament, glowing slowly between red and gold.
            int64_t period = 2400000;
            int64_t p = t % period;
            int a = (int)(p < period / 2 ? 255 * p / (period / 2)
                                         : 255 * (period - p) / (period / 2));
            Color red = {220, 0, 0}, gold = {230, 150, 10};
            Color c = {(uint8_t)(red.r + (gold.r - red.r) * a / 255),
                       (uint8_t)(red.g + (gold.g - red.g) * a / 255),
                       (uint8_t)(red.b + (gold.b - red.b) * a / 255)};
            grid.fill(food % kCols, food / kCols, c, setPixel);
        }
        for (int i = 0; i < len; i++) {
            int c = body[(tailIdx + i) % kCells];
            Color col;
            if (i == len - 1) {
                col = Color{170, 255, 120};  // The head.
            } else {
                // Evergreen, lighter toward the head.
                col = Color{0, (uint8_t)(70 + 130 * i / len), (uint8_t)(10 + 20 * i / len)};
            }
            if (over && won) {
                // A good game ends in gold.
                col = Color{230, 150, 10};
            }
            grid.fill(c % kCols, c / kCols, scale(col, fade), setPixel);
        }
    }

    int length() const { return len; }
    bool isOver() const { return over; }
    int games() const { return gamesPlayed; }

   private:
    Random rng;

    // The snake: a ring of cells, tail first. Cell = row * kCols + col.
    uint16_t body[kCells];
    int tailIdx = 0;
    int len = 0;
    uint8_t occ[kCells];  // 1 where the snake is.
    int food = -1;

    // Scratch for the AI.
    int16_t dist[kCells];
    uint16_t prev[kCells];
    uint16_t queue[kCells];
    uint16_t path[kCells];
    uint16_t simBody[kCells];
    uint8_t simOcc[kCells];

    int64_t nextMoveAt = 0;
    bool over = false;
    bool won = false;
    int64_t overAt = 0;
    int movesSinceFood = 0;
    int gamesPlayed = 0;

    static constexpr int kDX[4] = {1, 0, -1, 0};
    static constexpr int kDY[4] = {0, 1, 0, -1};

    static int cellAt(int x, int y) { return y * kCols + x; }
    int headCell() const { return body[(tailIdx + len - 1) % kCells]; }
    int tailCell() const { return body[tailIdx]; }

    void reset(int64_t at) {
        memset(occ, 0, sizeof occ);
        tailIdx = 0;
        len = 4;
        // Start low on the tree, where the cells are biggest, heading right.
        int y = 3;
        int x0 = 2 + (int)rng.below(kCols - 8);
        for (int i = 0; i < len; i++) {
            body[i] = (uint16_t)cellAt(x0 + i, y);
            occ[body[i]] = 1;
        }
        over = false;
        won = false;
        movesSinceFood = 0;
        nextMoveAt = at + kMoveUs;
        placeFood();
    }

    void endGame(int64_t at, bool good) {
        over = true;
        won = good;
        overAt = at;
        gamesPlayed++;
    }

    void placeFood() {
        if (len >= kCells) {
            food = -1;
            return;
        }
        for (int tries = 0; tries < 64; tries++) {
            int c = (int)rng.below(kCells);
            if (!occ[c]) {
                food = c;
                return;
            }
        }
        for (int c = 0; c < kCells; c++) {
            if (!occ[c]) {
                food = c;
                return;
            }
        }
        food = -1;
    }

    static int neighbor(int cell, int dx, int dy) {
        int x = cell % kCols + dx, y = cell / kCols + dy;
        if (x < 0 || x >= kCols || y < 0 || y >= kRows) {
            return -1;
        }
        return cellAt(x, y);
    }

    /// @brief Breadth-first search from `from` over cells not blocked: fills
    /// dist (-1 where unreachable) and prev.
    void bfs(const uint8_t* blocked, int from) {
        for (int i = 0; i < kCells; i++) {
            dist[i] = -1;
        }
        int qh = 0, qt = 0;
        dist[from] = 0;
        queue[qt++] = (uint16_t)from;
        while (qh < qt) {
            int c = queue[qh++];
            for (int d = 0; d < 4; d++) {
                int nb = neighbor(c, kDX[d], kDY[d]);
                if (nb < 0 || blocked[nb] || dist[nb] >= 0) {
                    continue;
                }
                dist[nb] = (int16_t)(dist[c] + 1);
                prev[nb] = (uint16_t)c;
                queue[qt++] = (uint16_t)nb;
            }
        }
    }

    int area(const uint8_t* blocked, int from) {
        bfs(blocked, from);
        int count = 0;
        for (int i = 0; i < kCells; i++) {
            count += dist[i] >= 0;
        }
        return count;
    }

    /// @brief Whether, after following path[0..pathLen) (which ends on the
    /// food), the snake could still get to its tail.
    bool tailReachableAfter(int pathLen) {
        memcpy(simBody, body, sizeof body);
        memcpy(simOcc, occ, sizeof occ);
        int t = tailIdx, l = len;
        for (int i = 0; i < pathLen; i++) {
            int c = path[i];
            if (i == pathLen - 1) {
                l++;
            } else {
                simOcc[simBody[t]] = 0;
                t = (t + 1) % kCells;
            }
            simBody[(t + l - 1) % kCells] = (uint16_t)c;
            simOcc[c] = 1;
        }
        if (l >= kCells) {
            return true;
        }
        int head = simBody[(t + l - 1) % kCells];
        int tail = simBody[t];
        simOcc[tail] = 0;
        simOcc[head] = 0;
        bfs(simOcc, head);
        return dist[tail] >= 0;
    }

    int chooseMove() {
        int head = headCell();
        int tail = tailCell();
        //
        // 1. The food, by the shortest path, if the tail's still reachable
        // after.
        if (food >= 0) {
            occ[tail] = 0;  // The tail moves out of the way as we move.
            occ[head] = 0;
            bfs(occ, head);
            occ[tail] = 1;
            occ[head] = 1;
            if (dist[food] > 0) {
                int pathLen = dist[food];
                int c = food;
                for (int i = pathLen - 1; i >= 0; i--) {
                    path[i] = (uint16_t)c;
                    c = prev[c];
                }
                if (tailReachableAfter(pathLen)) {
                    return path[0];
                }
            }
        }
        //
        // 2. Stall: of the moves that keep the tail reachable, take the one
        // farthest from it, which shuffles the body until a safe way to the
        // food opens up.
        int best = -1, bestScore = -1;
        for (int d = 0; d < 4; d++) {
            int nb = neighbor(head, kDX[d], kDY[d]);
            if (nb < 0 || (occ[nb] && nb != tail) || nb == food) {
                continue;
            }
            int nextTail = body[(tailIdx + 1) % kCells];
            memcpy(simOcc, occ, sizeof occ);
            simOcc[tail] = 0;
            simOcc[nb] = 0;
            simOcc[nextTail] = 0;
            bfs(simOcc, nb);
            if (dist[nextTail] < 0) {
                continue;
            }
            if (dist[nextTail] > bestScore) {
                bestScore = dist[nextTail];
                best = nb;
            }
        }
        if (best >= 0) {
            return best;
        }
        //
        // 3. Desperate: whichever move leaves the most room.
        int bestArea = -1;
        for (int d = 0; d < 4; d++) {
            int nb = neighbor(head, kDX[d], kDY[d]);
            if (nb < 0 || (occ[nb] && nb != tail)) {
                continue;
            }
            memcpy(simOcc, occ, sizeof occ);
            simOcc[tail] = 0;
            simOcc[nb] = 0;
            int a = area(simOcc, nb);
            if (a > bestArea) {
                bestArea = a;
                best = nb;
            }
        }
        return best;  // -1: nowhere to go.
    }

    void move(int next, int64_t at) {
        bool eats = next == food;
        movesSinceFood = eats ? 0 : movesSinceFood + 1;
        if (eats) {
            len++;
        } else {
            occ[tailCell()] = 0;
            tailIdx = (tailIdx + 1) % kCells;
        }
        body[(tailIdx + len - 1) % kCells] = (uint16_t)next;
        occ[next] = 1;
        if (eats) {
            placeFood();
            if (food < 0) {
                endGame(at, true);  // Filled the tree!
            }
        }
    }
};

}  // namespace arcade

#endif
