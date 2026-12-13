#include "ArcadeScene.h"

#include "Canvas.h"

arcade::TreeSnake ArcadeScene::snake;
arcade::TreeTetris ArcadeScene::tetris;
const arcade::ConeGrid ArcadeScene::snakeGrid(arcade::TreeSnake::shape());
const arcade::ConeGrid ArcadeScene::tetrisGrid(arcade::TreeTetris::shape());

void ArcadeScene::startClock(uint64_t now) {
    Animation::startClock(now);
    background->startClock(now);
    //
    // A new game, seeded from when the scene started (the same after a
    // reboot); it plays forward from there on the first step.
    uint32_t seed = (uint32_t)(now / 1000000);
    if (game == TETRIS) {
        tetris.start(seed);
    } else {
        snake.start(seed);
    }
}

void ArcadeScene::setFrameTime(uint64_t now) {
    Animation::setFrameTime(now);
    background->setFrameTime(now);
}

bool ArcadeScene::step() {
    aw.start();
    background->step();
    Canvas* c = canvas;
    int64_t t = (int64_t)elapsedUs();
    const arcade::ConeGrid& grid = game == TETRIS ? tetrisGrid : snakeGrid;
    //
    // Dim the night sky to a quarter over the playing field.
    for (int y = grid.firstStrand(); y <= grid.lastStrand(); y++) {
        for (int x = grid.rowBottom(0); x < grid.topPx(); x++) {
            RGB p = c->get(x, y);
            c->set(x, y, RGB(p.r / 4, p.g / 4, p.b / 4));
        }
    }
    auto set = [c](int x, int y, const arcade::Color& col) {
        c->set(x, y, RGB(col.r, col.g, col.b));
    };
    if (game == TETRIS) {
        tetris.advance(t);
        tetris.draw(grid, t, set);
    } else {
        snake.advance(t);
        snake.draw(grid, t, set);
    }
    aw.finish();
    return true;
}
