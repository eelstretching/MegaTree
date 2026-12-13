#ifndef CONE_GRID_H
#define CONE_GRID_H

#pragma once

// A rectangle of square cells, as the street sees them, laid onto the
// MegaTree's cone. Games (show/include/TreeSnake.h, TreeTetris.h) play on a
// plain grid of columns and rows and draw each cell through this.
//
// The tree is a cone of 32 strands hung from the topper, so the strands get
// closer together towards the top. A cell that's square from the street is a
// few strands wide everywhere, and as tall as that many strand gaps at its
// height: tall at the bottom, where the strands are far apart, and short near
// the top. That's the same "street unit" model as CitgoSign.h and SantaFace.h
// (one unit is the gap between two strands at that height, 6.4 pixels at the
// bottom, shrinking to nothing at the top), so the grid comes out as a fan,
// wide at the bottom and narrow at the top, with every cell the same shape.
//
// Two things make it read better than a straight mapping would:
//   - Every row is at least kMinRowPx pixels tall, so the top rows don't
//     vanish where a unit is less than a pixel (a row that would be thinner
//     pushes the ones above it up a little).
//   - Rows tall enough (gapFromPx and up) leave their top pixel dark, a thin
//     line between one row of cells and the next, so a stack of cells reads
//     as cells and not one blob. The strands themselves separate the columns.
//
// Canvas coordinates as everywhere in the show: x up the strand from the
// bottom, y the strand, left to right from the street. Plain C++ with no Pico
// dependencies, so show/test can draw it on a computer. Small (a few hundred
// bytes), the row table worked out once in the constructor.

#include <math.h>
#include <stdint.h>

namespace arcade {

struct Color {
    uint8_t r, g, b;
};

constexpr Color scale(const Color& c, int a) {
    return Color{(uint8_t)(c.r * a / 255), (uint8_t)(c.g * a / 255),
                 (uint8_t)(c.b * a / 255)};
}

class ConeGrid {
   public:
    static constexpr int kMaxRows = 40;
    static constexpr int kMinRowPx = 2;

    struct Shape {
        /// @brief The leftmost strand of the grid (0 is the street's left).
        int firstStrand = 0;
        /// @brief How many strands one cell is wide.
        int strandsPerCol = 2;
        int cols = 16;
        int rows = 28;
        /// @brief Pixel the bottom row starts at: above the ground on every
        /// strand (TreeBottoms.h).
        int bottomPx = 18;
        /// @brief Rows this many pixels tall or taller get a dark line along
        /// their top.
        int gapFromPx = 5;
        int height = 200;
        /// @brief Pixels up the strand per street unit at the bottom, the same
        /// as SantaFace's and CitgoSign's.
        float pxPerUnitAtBottom = 6.4f;
    };

    explicit ConeGrid(const Shape& shape) : s(shape) {
        if (s.rows > kMaxRows) {
            s.rows = kMaxRows;
        }
        //
        // A cell is strandsPerCol units tall, as it's that many wide.
        float k = (float)s.height / s.pxPerUnitAtBottom;
        float u0 = -k * logf(1.0f - (float)s.bottomPx / (float)s.height);
        float units = (float)s.strandsPerCol;
        rowStart[0] = s.bottomPx;
        for (int r = 1; r <= s.rows; r++) {
            float u = u0 + units * (float)r;
            int px = (int)lroundf((float)s.height * (1.0f - expf(-u / k)));
            if (px < rowStart[r - 1] + kMinRowPx) {
                px = rowStart[r - 1] + kMinRowPx;
            }
            if (px > s.height) {
                px = s.height;
            }
            rowStart[r] = (int16_t)px;
        }
    }

    int cols() const { return s.cols; }
    int rows() const { return s.rows; }
    int firstStrand() const { return s.firstStrand; }
    int lastStrand() const { return s.firstStrand + s.cols * s.strandsPerCol - 1; }
    /// @brief The first pixel of row r (0 at the bottom); rowBottom(rows())
    /// is just above the top row.
    int rowBottom(int r) const { return rowStart[r]; }
    int rowHeight(int r) const { return rowStart[r + 1] - rowStart[r]; }
    /// @brief The pixel just above the grid.
    int topPx() const { return rowStart[s.rows]; }

    /// @brief Fills a cell.
    /// @param col 0 on the street's left
    /// @param row 0 at the bottom
    /// @param setPixel called as setPixel(x, y, color)
    template <typename Set>
    void fill(int col, int row, const Color& c, Set setPixel) const {
        if (col < 0 || col >= s.cols || row < 0 || row >= s.rows) {
            return;
        }
        int x0 = rowStart[row], x1 = rowStart[row + 1];
        if (x1 - x0 >= s.gapFromPx) {
            x1--;
        }
        int y0 = s.firstStrand + col * s.strandsPerCol;
        for (int y = y0; y < y0 + s.strandsPerCol; y++) {
            for (int x = x0; x < x1; x++) {
                setPixel(x, y, c);
            }
        }
    }

   private:
    Shape s;
    int16_t rowStart[kMaxRows + 1] = {};
};

/// @brief A small, fast random number generator (xorshift32), so a game
/// plays the same from the same seed: the same on a computer as on the tree,
/// and again after a reboot partway through.
struct Random {
    uint32_t state = 1;
    void seed(uint32_t s) {
        // Mix the seed so nearby seeds don't start alike.
        s ^= s >> 16;
        s *= 0x7feb352d;
        s ^= s >> 15;
        s *= 0x846ca68b;
        s ^= s >> 16;
        state = s ? s : 0x9e3779b9;
    }
    uint32_t next() {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return state = x;
    }
    /// @brief 0 to n - 1.
    uint32_t below(uint32_t n) { return next() % n; }
};

}  // namespace arcade

#endif
