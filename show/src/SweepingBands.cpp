#include "SweepingBands.h"

#include <math.h>

static constexpr float kTwoPi = 6.28318531f;

SweepingBands::SweepingBands(Canvas* canvas, BandColors* colors,
                             const Shape& shape)
    : Animation(canvas, nullptr, 0), colors(colors), shape(shape) {
    setName("SweepingBands");
    strandPhase.resize(canvas->getHeight());
    twistPhase.resize(canvas->getWidth());
}

void SweepingBands::init() { canvas->clear(); }

bool SweepingBands::step() {
    if (colors->empty()) {
        canvas->clear();
        return true;
    }
    uint64_t t = elapsedUs();
    colors->update(t);
    //
    // Positions are in cycles: one band of each color.
    double perCycle = colors->count();

    //
    // Turning: the bands move one band width every secondsPerBand. Taking
    // that off each strand's place moves them toward higher strand numbers.
    uint32_t turn = 0;
    float perBand = fabsf(shape.secondsPerBand);
    if (perBand > 0.001f) {
        turn = BandColors::travel(t, (uint64_t)(perBand * perCycle * 1e6));
        if (shape.secondsPerBand < 0) {
            turn = 0u - turn;
        }
    }
    int strands = (int)strandPhase.size();
    for (int y = 0; y < strands; y++) {
        double bands = shape.bands * (y + 0.5) / strands;
        strandPhase[y] = BandColors::toPhase(bands / perCycle) - turn;
    }

    //
    // The twist, swaying slowly, then how far round it takes each pixel up
    // the strand.
    float twist = shape.twist;
    if (shape.swaySeconds > 0) {
        uint64_t swayUs = (uint64_t)(shape.swaySeconds * 1e6f);
        twist *= 1 + shape.sway * sinf(kTwoPi * (float)(t % swayUs) / swayUs);
    }
    int len = (int)twistPhase.size();
    for (int x = 0; x < len; x++) {
        double h = len > 1 ? pow((double)x / (len - 1), shape.curve) : 0;
        twistPhase[x] = BandColors::toPhase(twist * h / perCycle);
    }

    for (int y = 0; y < strands; y++) {
        uint32_t base = strandPhase[y];
        for (int x = 0; x < len; x++) {
            canvas->set(x, y, colors->mix(base + twistPhase[x]));
        }
    }
    return true;
}
