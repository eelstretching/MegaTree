#ifndef TREE_TEXT_H
#define TREE_TEXT_H

#pragma once

// Upright text for the MegaTree's canvas, which has one row per strand: x
// runs up the strand from the bottom, and y is the strand, left to right as
// seen from the street. A glyph's columns go one per strand, and its rows are
// stretched up the strands by a scale factor, since the pixels on a strand
// are about a quarter of the spacing between strands at the height the text
// sits.
//
// Plain C++ with no Pico dependencies, so show/test can check it on a
// computer.

#include "font_common.h"

namespace treetext {

/// @brief Find the record for a character in a BDF font, or nullptr.
inline const int* glyph(const bdf_font_t& font, char c) {
    int code = (unsigned char)c;
    int first = font.meta[FONT_META_FIRST_CHAR];
    int last = font.meta[FONT_META_LAST_CHAR];
    if (code < first || code > last) {
        return nullptr;
    }
    int off = font.index[code - first];
    return off < 0 ? nullptr : &font.data[off];
}

/// @brief How many strands the text takes up, with each character's advance.
inline int width(const bdf_font_t& font, const char* text) {
    int w = 0;
    for (const char* p = text; *p; p++) {
        const int* g = glyph(font, *p);
        w += g ? g[5] : font.meta[FONT_META_BBX_WIDTH];
    }
    return w;
}

/// @brief Draws the text upright, with its left edge on strand y and its
/// baseline at height x, calling plot(x, y) for each lit pixel. Pixels off
/// the canvas are still passed to plot, which has to ignore them.
/// @param scale how many pixels up the strand each row of the glyph takes.
template <typename Plot>
void draw(const bdf_font_t& font, const char* text, int y, int x, int scale,
          Plot plot) {
    for (const char* p = text; *p; p++) {
        const int* g = glyph(font, *p);
        if (g == nullptr) {
            y += font.meta[FONT_META_BBX_WIDTH];
            continue;
        }
        int w = g[1];
        int h = g[2];
        int xoff = g[3];
        int yoff = g[4];
        int rowBytes = (w + 7) / 8;
        for (int r = 0; r < h; r++) {
            int bits = g[7 + r];
            // How far above the baseline this row of the glyph is. Row 0 is
            // the top.
            int up = yoff + (h - 1 - r);
            for (int c = 0; c < w; c++) {
                if (bits & (1 << (rowBytes * 8 - 1 - c))) {
                    for (int k = 0; k < scale; k++) {
                        plot(x + up * scale + k, y + xoff + c);
                    }
                }
            }
        }
        y += g[5];
    }
}

}  // namespace treetext

#endif
