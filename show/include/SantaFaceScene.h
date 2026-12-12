#ifndef SANTA_FACE_SCENE_H
#define SANTA_FACE_SCENE_H

#pragma once

#include "Animation.h"
#include "SantaFace.h"

/// @brief Santa's face on the MegaTree, over another animation (a snowy
/// night of TwinkleFox, in the show): red hat with a white trim and a
/// shimmering pompom, big red nose, rosy cheeks and a white beard, and now
/// and then a wink. See SantaFace.h.
class SantaFaceScene : public Animation {
    Animation* background;
    // Where every pixel of the face is, 6.4 KB: kept off the stack (main()
    // keeps the show's animations on core 0's stack, which is already
    // full), and there's only ever one Santa.
    static santaface::Face<32, 200> face;

   public:
    /// @param canvas the tree, 200 pixels up and 32 strands across
    /// @param background what shows round the face; it's stepped every frame
    SantaFaceScene(Canvas* canvas, Animation* background)
        : Animation(canvas, nullptr, 0), background(background) {}

    int getFPS() override { return 0; }
    void init() override { background->init(); }
    void startClock(uint64_t now) override;
    void setFrameTime(uint64_t now) override;
    bool step() override;
    void finish() override { background->finish(); }
};

#endif
