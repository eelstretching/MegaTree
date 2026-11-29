#include "TreeGreetings.h"

#include "6x10_font.h"
#include "TreeText.h"

TreeGreetings::TreeGreetings(Canvas* canvas, int baseX, int scale,
                             uint32_t usPerStrand, int gap)
    : Animation(canvas, nullptr),
      baseX(baseX),
      scale(scale),
      usPerStrand(usPerStrand > 0 ? usPerStrand : 1),
      gap(gap) {}

void TreeGreetings::add(const char* text, const RGB& color) {
    int width = treetext::width(font_6x10, text);
    greetings.push_back({text, color, width, total});
    total += width + gap;
}

void TreeGreetings::draw(const Greeting& g, int y) {
    Canvas* c = canvas;
    RGB color = g.color;
    treetext::draw(font_6x10, g.text, y, baseX, scale,
                   [c, &color](int x, int strand) { c->set(x, strand, color); });
}

bool TreeGreetings::step() {
    canvas->clear();
    if (total == 0) {
        return true;
    }
    int strands = canvas->getHeight();
    int s = (int)((elapsedUs() / usPerStrand) % (uint64_t)total);
    for (const Greeting& g : greetings) {
        //
        // How far the greeting has come in from the right hand edge. Near the
        // start of the stream, the end of the last greeting can still be on
        // its way out from the time round before.
        for (int d : {s - g.start, s - g.start + total}) {
            int y = strands - d;
            if (y < strands && y + g.width > 0) {
                draw(g, y);
            }
        }
    }
    return true;
}
