#ifndef ARCADE_SCENE_H
#define ARCADE_SCENE_H

#pragma once

#include "Animation.h"
#include "ConeGrid.h"
#include "TreeSnake.h"
#include "TreeTetris.h"

/// @brief Snake or Tetris playing itself on the MegaTree, now and then in
/// place of Candy cane (ShowDirector::arcadeGame), over a night sky: the
/// background animation (snowy TwinkleFox in the show), dimmed to a quarter
/// where the game is so the twinkles don't look like pieces.
///
/// The games play on a rectangle of square cells mapped onto the cone
/// (show/include/ConeGrid.h), so they keep their shape from the street.
/// They go by the time since the scene started, seeded from that time, so a
/// reboot partway through picks the game up where it was.
class ArcadeScene : public Animation {
   public:
    enum Game { NONE = 0, SNAKE = 1, TETRIS = 2 };

    /// @param canvas the tree, 200 pixels up and 32 strands across
    /// @param background what shows round the game; stepped every frame
    /// @param snakeOn, tetrisOn the grids the games play on, or nullptr for
    /// the MegaTree's (TreeSnake::shape(), TreeTetris::shape()); not copied
    ArcadeScene(Canvas* canvas, Animation* background,
                const arcade::ConeGrid* snakeOn = nullptr,
                const arcade::ConeGrid* tetrisOn = nullptr)
        : Animation(canvas, nullptr, 0),
          background(background),
          snakeOn(snakeOn != nullptr ? snakeOn : &snakeGrid),
          tetrisOn(tetrisOn != nullptr ? tetrisOn : &tetrisGrid) {
        setName("Arcade");
    }

    /// @brief Which game the next start plays.
    void setGame(Game g) { game = g == TETRIS ? TETRIS : SNAKE; }
    Game getGame() const { return game; }

    int getFPS() override { return 0; }
    void init() override { background->init(); }
    void startClock(uint64_t now) override;
    void setFrameTime(uint64_t now) override;
    bool step() override;
    void finish() override { background->finish(); }

   private:
    Animation* background;
    Game game = SNAKE;
    const arcade::ConeGrid* snakeOn;
    const arcade::ConeGrid* tetrisOn;
    // About 6 KB between them: kept off core 0's stack, which main() has
    // already filled with the show's animations.
    static arcade::TreeSnake snake;
    static arcade::TreeTetris tetris;
    static const arcade::ConeGrid snakeGrid;
    static const arcade::ConeGrid tetrisGrid;
};

#endif
