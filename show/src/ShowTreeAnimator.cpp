#include "ShowTreeAnimator.h"

#include <stdio.h>

namespace show {

void ShowTopper::start(SceneId scene, bool hanukkah, bool santaFace) {
    TopperAnimation* a = scenes[scene];
    if (hanukkah && hanukkahScene != nullptr) {
        a = hanukkahScene;
    } else if (santaFace && santaFaceScene != nullptr) {
        a = santaFaceScene;
    }
    begin(a);
}

void ShowTopper::begin(TopperAnimation* a) {
    if (current != nullptr) {
        current->finish();
    }
    current = a;
    topper->clear();
    owedUs = 0;
    if (current != nullptr) {
        current->init();
    }
}

void ShowTopper::frame(ShowDirector& director, uint32_t usPerFrame,
                       int level) {
    uint8_t r, g, b;
    if (director.solidColor(r, g, b)) {
        topper->fill(RGB(r, g, b));  // Home Assistant's solid color.
    } else if (!director.on() || current == nullptr) {
        topper->clear();
    } else {
        int fps = current->getFPS();
        uint32_t period = 1000000 / (fps > 0 ? fps : 30);
        owedUs += usPerFrame;
        int n = 0;
        while (owedUs >= period && n < 4) {
            owedUs -= period;
            n++;
            if (!current->step()) {
                current->finish();
                current->init();
            }
        }
        if (owedUs >= period) {
            owedUs = 0;  // Too far behind; don't try to catch up.
        }
    }
    topper->setBrightness(
        level < 0 ? director.faded(brightness)
                  : (uint8_t)((uint32_t)brightness * (uint32_t)level / 255));
    topper->show();
}

void ShowTopper::strandFrame(const RGB& color) {
    topper->fill(color);
    topper->setBrightness(brightness);
    topper->show();
}

void ShowTreeAnimator::drawRuler(int pixels) {
    //
    // Blocks of 5 up from the bottom, red, white, green, white, ... so the
    // pixels lying on the ground can be counted from a window: "two blocks
    // and three" is 13. Every 8th strand (the first of each output board's
    // eight: strands 1, 9, 17 and 25 from the left) gets a blue pixel just
    // above the top, to keep count of the strands.
    static const RGB colors[] = {RGB(255, 0, 0), RGB(255, 255, 255),
                                 RGB(0, 255, 0), RGB(255, 255, 255)};
    canvas->clear();
    int w = canvas->getWidth();
    int strands = canvas->getHeight();
    int top = pixels < w ? pixels : w;
    for (int s = 0; s < strands; s++) {
        for (int x = 0; x < top; x++) {
            canvas->set(x, s, colors[(x / 5) % 4]);
        }
        if (s % 8 == 0 && top + 1 < w) {
            canvas->set(top + 1, s, RGB(0, 0, 255));
        }
    }
}

void ShowTreeAnimator::drawStrandTest(int mode) {
    //
    // Every strand its whole length, red, green, blue, red, ... from the
    // left, so a strand carrying its neighbor's data shows up as two of a
    // color side by side. The first strand of each 8 (each output board) gets
    // a white band halfway up to count by. Or one strand alone, white.
    static const RGB colors[] = {RGB(255, 0, 0), RGB(0, 255, 0),
                                 RGB(0, 0, 255)};
    canvas->clear();
    int w = canvas->getWidth();
    int rows = canvas->getHeight();
    for (int y = 0; y < rows; y++) {
        int s = y / rowsPerStrand;
        if (mode > 0) {
            if (s == mode - 1) {
                canvas->fillRow(y, RGB(255, 255, 255));
            }
            continue;
        }
        canvas->fillRow(y, colors[s % 3]);
        if (s % 8 == 0 && rowsPerStrand == 1) {
            for (int x = w / 2 - 5; x < w / 2 + 5; x++) {
                canvas->set(x, y, RGB(255, 255, 255));
            }
        }
    }
}

bool ShowTreeAnimator::checkNewYear() {
    bool ny = newYearScene != nullptr && director.newYear();
    if (ny == inNewYear) {
        if (ny && topper != nullptr) {
            bool celebrating =
                (int64_t)frameTime >= director.newYearMidnight();
            if (celebrating != newYearCelebrating) {
                newYearCelebrating = celebrating;
                topper->startNewYear(celebrating);
            }
        }
        return false;
    }
    inNewYear = ny;
    if (current != nullptr) {
        current->finish();
        current = nullptr;
    }
    canvas->clear();
    if (!ny) {
        //
        // Lights off, or N at the end of a dry run: back to the show.
        return director.on();
    }
    //
    // The countdown goes by the show clock alone (how long it is until
    // midnight), so it's in the right place whenever it starts: on time, or
    // after a reboot in the middle of it.
    int64_t midnight = director.newYearMidnight();
    newYearScene->setMidnight(midnight, director.newYearYear());
    current = newYearScene;
    startAnimation(current, frameTime);
    newYearCelebrating = (int64_t)frameTime >= midnight;
    if (topper != nullptr) {
        topper->startNewYear(newYearCelebrating);
    }
    return false;
}

bool ShowTreeAnimator::step() {
    uint64_t now = clockUs();
    frameTime = now - now % usPerFrame;
    director.poll();

    frameWatch.start();
    stepWatch.start();
    bool starts = director.update(frameTime);
    if (checkNewYear()) {
        starts = true;
    }
    if (starts && !inNewYear) {
        //
        // (While the New Year's countdown plays, the loop's scenes come and
        // go underneath it unseen.)
        const Position& pos = director.position();
        if (current != nullptr) {
            current->finish();
        }
        current = scenes[pos.scene];
        if ((pos.reelFlags & REEL_ALT) && alternates[pos.scene] != nullptr) {
            current = alternates[pos.scene];
        }
        //
        // In the show, Hanukkah's nights have the menorah in Greetings'
        // place. The reel has both, one after the other: the greetings,
        // then the menorah with tonight's candles (or all 8).
        int night = director.menorahNight();
        if (night > 0) {
            if (menorah != nullptr) {
                menorah->setNight(night);
                current = menorah;
            } else if (hanukkahScene != nullptr) {
                current = hanukkahScene;
            }
        }
        //
        // Santa's face takes turns with the Citgo sign.
        bool face = santaFaceScene != nullptr && director.santaFace();
        if (face) {
            current = santaFaceScene;
        }
        //
        // Now and then a game takes Candy cane's place.
        int game = arcade != nullptr ? director.arcadeGame() : 0;
        if (game > 0) {
            arcade->setGame(game == 2 ? ArcadeScene::TETRIS : ArcadeScene::SNAKE);
            current = arcade;
        }
        reelSantaDue = santa != nullptr && (pos.reelFlags & REEL_SANTA);
        canvas->clear();
        if (current != nullptr) {
            //
            // Start it when the scene started, so that it's where it would be
            // on any other prop, then tell it about the previous frame so its
            // first step moves it one frame rather than the whole way there.
            uint64_t start = (uint64_t)pos.sceneStartUs;
            startAnimation(current, start);
            if (frameTime > start + usPerFrame) {
                current->setFrameTime(frameTime - usPerFrame);
            }
        }
        if (topper != nullptr) {
            topper->start(pos.scene, night > 0, face);
        }
    }
    if (director.ruler() > 0 || director.strandColors() != 0) {
        //
        // The ruler, for counting the pixels on the ground, or the strand
        // colors, whatever the show's doing: when it goes off, the director
        // starts the scene again.
        if (director.strandColors() != 0) {
            drawStrandTest(director.strandColors());
        } else {
            drawRuler(director.ruler());
        }
        stepWatch.finish();
        canvas->setBrightness(brightness);
        showWatch.start();
        canvas->show();
        showWatch.finish();
        int mode = director.strandColors();
        if (topper != nullptr && mode != 0) {
            //
            // The star is one more strand after the last: next in the colors,
            // or white when it's asked for alone, whether or not the show's
            // on.
            static const RGB colors[] = {RGB(255, 0, 0), RGB(0, 255, 0),
                                         RGB(0, 0, 255)};
            int star = director.topperStrandNumber();
            topper->strandFrame(mode < 0    ? colors[(star - 1) % 3]
                                : mode == star ? RGB(255, 255, 255)
                                               : RGB::Black);
        } else if (topper != nullptr) {
            topper->frame(director, usPerFrame);
        }
        frameWatch.finish();
        frameCount++;
        waitForNextFrame();
        return true;
    }
    if (santa != nullptr && director.takeSantaRequest()) {
        santa->flyNow();
    }
    if (reelSantaDue && director.on() &&
        director.position().usIntoScene >= kReelSantaUs) {
        reelSantaDue = false;
        santa->flyNow();
    }
    uint8_t r, g, b;
    if (!director.on()) {
        if (current != nullptr) {
            current->finish();
            current = nullptr;
        }
        canvas->clear();
    } else if (director.solidColor(r, g, b)) {
        //
        // Home Assistant's solid color, in place of the scene (which starts
        // over when it ends).
        canvas->fill(RGB(r, g, b));
    } else if (current != nullptr) {
        int n = stepsDue(current);
        for (int i = 0; i < n; i++) {
            current->setFrameTime(frameTime);
            if (!current->step()) {
                current->finish();
                startAnimation(current, frameTime);
                break;
            }
        }
    }
    stepWatch.finish();

    int level = inNewYear ? director.newYearLevel() : -1;
    canvas->setBrightness(
        level < 0 ? director.faded(brightness)
                  : (uint8_t)((uint32_t)brightness * (uint32_t)level / 255));
    showWatch.start();
    canvas->show();
    showWatch.finish();
    if (topper != nullptr) {
        topper->frame(director, usPerFrame, level);
    }
    frameWatch.finish();
    frameCount++;

    waitForNextFrame();
    return true;
}

}  // namespace show
