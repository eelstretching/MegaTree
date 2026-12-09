#include "LeapColors.h"

#include <stdio.h>

#include "ShowDirector.h"

namespace show {

const RGB LeapColors::kPool[kPoolSize] = {
    RGB(255, 0, 0),      // Red
    RGB(0, 255, 0),      // Green
    RGB(255, 255, 255),  // White
    RGB(213, 181, 52),   // Gold
    RGB(120, 190, 255),  // Ice blue
};

const char* const LeapColors::kPoolNames[kPoolSize] = {
    "red", "green", "white", "gold", "ice blue",
};

namespace {

/// SplitMix64: a good spread of bits from a seed as plain as a count of
/// seconds, the same on every prop.
struct Dice {
    uint64_t state;
    explicit Dice(uint64_t seed) : state(seed) {}
    uint64_t next() {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    /// A number from 0 to n - 1.
    uint32_t below(uint32_t n) { return (uint32_t)(next() % n); }
};

}  // namespace

LeapColors::~LeapColors() {
    for (auto& m : maps) {
        delete m.map;
    }
}

ArrayColorMap* LeapColors::add(uint8_t slots, bool solid, uint8_t which,
                               std::initializer_list<uint8_t> counts) {
    ArrayColorMap* map = new ArrayColorMap(slots);
    for (int i = 0; i < slots; i++) {
        map->addColor(kPool[i % 2]);
    }
    maps.push_back({map, slots, solid, which, counts});
    return map;
}

ColorMap* LeapColors::cycle(uint8_t slots,
                            std::initializer_list<uint8_t> counts) {
    return add(slots, false, 0, counts);
}

ColorMap* LeapColors::solid(uint8_t slots, uint8_t which) {
    return add(slots, true, which, {1});
}

void LeapColors::pick(uint64_t startUs) {
    //
    // Scenes start on whole seconds; rounding is only for safety.
    Dice dice((startUs + 500000) / 1000000);
    isRainbow = dice.below(kRainbowOneIn) == 0 ||
                (director != nullptr && director->rainbowLeap());
    uint8_t hue = (uint8_t)dice.below(256);
    //
    // Red or green first, then the rest in any order.
    uint8_t order[kPoolSize];
    order[0] = (uint8_t)dice.below(2);
    order[1] = 1 - order[0];
    for (int i = 2; i < kPoolSize; i++) {
        order[i] = (uint8_t)i;
    }
    for (int i = kPoolSize - 1; i > 1; i--) {
        int j = 1 + (int)dice.below(i);
        uint8_t t = order[i];
        order[i] = order[j];
        order[j] = t;
    }

    for (auto& m : maps) {
        uint8_t n = m.counts.empty()
                        ? 2
                        : m.counts[dice.below((uint32_t)m.counts.size())];
        for (int i = 0; i < m.slots; i++) {
            if (isRainbow) {
                uint8_t h = (uint8_t)(hue + (m.solid ? m.which * 128 : 0) +
                                      i * 256 / m.slots);
                m.map->setColor(i, RGB(HSV(h, 255, 255)));
            } else if (m.solid) {
                m.map->setColor(i, kPool[order[m.which % kPoolSize]]);
            } else {
                m.map->setColor(i, kPool[order[(i % n) % kPoolSize]]);
            }
        }
    }

    if (isRainbow) {
        printf("Leap colors: rainbow\n");
    } else {
        printf("Leap colors, first to last: %s, %s, %s, %s, %s\n",
               kPoolNames[order[0]], kPoolNames[order[1]],
               kPoolNames[order[2]], kPoolNames[order[3]],
               kPoolNames[order[4]]);
    }
}

}  // namespace show
