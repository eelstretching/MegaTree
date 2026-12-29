#ifndef SHOWTREEANIMATOR_H
#define SHOWTREEANIMATOR_H

#pragma once

#include "Animator.h"
#include "ArcadeScene.h"
#include "Menorah.h"
#include "NewYearScene.h"
#include "SantaFlight.h"
#include "ShowDirector.h"
#include "Topper.h"
#include "TopperAnimation.h"

namespace show {

/// @brief Runs the star topper's part of the show alongside the tree, in the
/// tree's frame loop (so the two never wait on each other). Topper
/// animations step once per their own frame, 30 a second by default.
class ShowTopper {
   protected:
    Topper* topper;
    uint8_t brightness;
    TopperAnimation* scenes[NUM_SCENES] = {};
    TopperAnimation* current = nullptr;
    TopperAnimation* hanukkahScene = nullptr;
    TopperAnimation* santaFaceScene = nullptr;
    TopperAnimation* newYearCountdown = nullptr;
    TopperAnimation* newYearCelebrate = nullptr;
    uint32_t owedUs = 0;

    void begin(TopperAnimation* a);

   public:
    ShowTopper(Topper* topper, uint8_t brightness)
        : topper(topper), brightness(brightness) {}

    /// @brief Says what the topper shows in a scene. Leave a scene unset to
    /// keep the topper dark in it.
    void set(SceneId scene, TopperAnimation* a) { scenes[scene] = a; }

    /// @brief What the topper shows while the tree shows the menorah.
    void setHanukkah(TopperAnimation* a) { hanukkahScene = a; }

    /// @brief What the topper shows while the tree shows Santa's face.
    void setSantaFace(TopperAnimation* a) { santaFaceScene = a; }

    /// @brief What the topper shows during the tree's New Year's countdown,
    /// and after midnight.
    void setNewYear(TopperAnimation* countdown, TopperAnimation* celebrate) {
        newYearCountdown = countdown;
        newYearCelebrate = celebrate;
    }

    /// @brief Starts the New Year's countdown's animation, or the
    /// celebration's.
    void startNewYear(bool celebrating) {
        begin(celebrating ? newYearCelebrate : newYearCountdown);
    }

    /// @brief Starts a scene.
    /// @param hanukkah if true, the Hanukkah animation (if there is one) in
    /// place of the scene's own
    /// @param santaFace if true, Santa's face's animation (if there is one)
    /// in place of the scene's own
    void start(SceneId scene, bool hanukkah = false, bool santaFace = false);

    /// @brief Steps (as often as the animation's due), fades and shows the
    /// topper for one frame of the tree.
    /// @param level the fade level out of 255, or -1 for the director's
    void frame(ShowDirector& director, uint32_t usPerFrame, int level = -1);

    /// @brief Shows the topper as the O command's last strand for one frame:
    /// all one color, or dark.
    void strandFrame(const RGB& color);
};

/// @brief Runs the tree's part of the show: plays each scene's animation
/// when the schedule says, on the shared show clock, fading through black at
/// every change. Optionally runs the star topper in the same frame loop.
///
/// Animations that go by the clock are started at the moment their scene
/// started, as every prop sees it, so they're in the same place on every
/// prop and after a reboot. An animation that finishes before its scene is
/// over starts again.
class ShowTreeAnimator : public Animator {
   protected:
    ShowDirector& director;
    uint8_t brightness;
    Animation* scenes[NUM_SCENES] = {};
    Animation* alternates[NUM_SCENES] = {};
    Animation* current = nullptr;
    ShowTopper* topper = nullptr;
    Menorah* menorah = nullptr;
    Animation* hanukkahScene = nullptr;
    Animation* santaFaceScene = nullptr;
    ArcadeScene* arcade = nullptr;
    SantaFlight* santa = nullptr;
    // New Year's Eve: the countdown, whether it's playing, and whether it's
    // past midnight (for the topper).
    NewYearScene* newYearScene = nullptr;
    bool inNewYear = false;
    bool newYearCelebrating = false;

    /// @brief Starts (or stops) the New Year's countdown when the director
    /// says it's time.
    /// @return true if the show's own scene has to start again (the
    /// countdown's over and the show's still on)
    bool checkNewYear();
    // In the reel, Santa takes off a few seconds into this Hearth.
    bool reelSantaDue = false;

    /// @brief Draws the ruler (see ShowDirector's R command).
    void drawRuler(int pixels);

    /// @brief Draws the strand colors (see ShowDirector's O command).
    void drawStrandTest(int mode);
    int rowsPerStrand = 1;

   public:
    /// @param canvas the tree
    /// @param director where the show is
    /// @param brightness the brightness to show at, when not fading
    /// @param fps the show's frame rate
    ShowTreeAnimator(Canvas* canvas, ShowDirector& director,
                     uint8_t brightness, int fps = kDefaultFPS)
        : Animator(canvas, fps), director(director), brightness(brightness) {
        director.enableRuler();
        director.setFrameCounters(&missedFrames, &frameCount);
        director.enableStrandTest(canvas->getHeight());
    }

    /// @brief For a canvas that folds each strand into several rows (the
    /// mini tree's zig-zag of four 50s): how many rows make one strand, for
    /// the strand colors.
    void setRowsPerStrand(int rows) {
        rowsPerStrand = rows > 0 ? rows : 1;
        director.enableStrandTest(canvas->getHeight() / rowsPerStrand);
    }

    /// @brief Says what the tree shows in a scene. Leave a scene unset to
    /// keep the tree dark in it.
    void set(SceneId scene, Animation* a) { scenes[scene] = a; }

    /// @brief A second animation for a scene, played by playlist entries
    /// flagged REEL_ALT (the office tree's red and green Swirl, say).
    /// @param name what the director calls it in the help and status
    void setAlternate(SceneId scene, Animation* a, const char* name) {
        alternates[scene] = a;
        director.setAltName(scene, name);
    }

    void setTopper(ShowTopper* t) {
        topper = t;
        if (t != nullptr) {
            director.enableTopperStrand();
        }
    }

    /// @brief Plays a menorah in place of the Greetings scene on the nights
    /// of Hanukkah, with the night's candles lit. Turns on the director's M
    /// command.
    /// @brief For a tree without a menorah (the mini tree): what it shows
    /// while the MegaTree shows the menorah. Turns on the director's M
    /// command.
    void setHanukkah(Animation* a) {
        hanukkahScene = a;
        director.enableMenorah();
    }

    void setMenorah(Menorah* m) {
        menorah = m;
        director.enableMenorah();
    }

    /// @brief Plays Santa's face in place of the Citgo scene every other
    /// time round the loop (ShowDirector::santaFace), and turns on the
    /// director's H help.
    void setSantaFace(Animation* a) {
        santaFaceScene = a;
        director.enableSantaFace();
    }

    /// @brief Plays Snake or Tetris in place of Candy cane now and then
    /// (ShowDirector::arcadeGame), and turns on the director's P help.
    void setArcade(ArcadeScene* a) {
        arcade = a;
        director.enableArcade();
    }

    /// @brief Plays Santa's flights in a scene, and turns on the director's
    /// F command, which jumps to that scene and sends Santa straight away.
    void setSanta(SceneId scene, SantaFlight* s) {
        santa = s;
        scenes[scene] = s;
        director.enableSanta(scene, s->getFirstUs(), s->getEveryUs(),
                             s->flightUs());
    }

    /// @brief Plays the New Year's Eve countdown in place of the loop on
    /// New Year's Eve, from when the countdown starts until lights off.
    void setNewYear(NewYearScene* s) {
        newYearScene = s;
        director.enableNewYear(s->countdownUs());
    }

    uint64_t clockUs() override { return director.clockUs(); }

    void init() override {}

    /// @brief Draws and shows one frame, then waits for the next.
    bool step() override;
};

}  // namespace show

#endif
