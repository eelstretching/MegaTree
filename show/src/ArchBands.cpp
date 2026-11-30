#include "ArchBands.h"

ArchBands::ArchBands(ArchSet* arches, BandColors* colors, float pixelsPerBand,
                     float secondsPerBand, float lagBands)
    : Archimation(arches, nullptr, 0),
      colors(colors),
      pixelsPerBand(pixelsPerBand > 0.1f ? pixelsPerBand : 0.1f),
      secondsPerBand(secondsPerBand),
      lagBands(lagBands) {
    setName("ArchBands");
}

bool ArchBands::step() {
    if (colors->empty()) {
        arches->clear();
        return true;
    }
    uint64_t t = elapsedUs();
    colors->update(t);
    double perCycle = colors->count();
    //
    // Taking the travel off moves the bands up the legs, toward the apex.
    uint32_t climb = 0;
    if (secondsPerBand > 0.001f) {
        climb = BandColors::travel(
            t, (uint64_t)(secondsPerBand * perCycle * 1e6));
    }
    uint32_t perPixel = BandColors::toPhase(1.0 / (pixelsPerBand * perCycle));
    uint n = arches->getNumArches();
    uint first = arches->getFirstShowArch();
    for (uint i = 0; i < n; i++) {
        Arch* arch = arches->getArch(i);
        uint32_t base =
            0u - climb - BandColors::toPhase((first + i) * lagBands / perCycle);
        uint apex = arch->getApex();
        for (uint p = 0; p < apex; p++) {
            arch->setMirrored(p, colors->mix(base + p * perPixel));
        }
        if (arch->getNumPixels() % 2 == 1) {
            arch->set(apex, colors->mix(base + apex * perPixel));
        }
    }
    return true;
}
