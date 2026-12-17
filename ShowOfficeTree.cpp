//
// The office tree: a desk-size tree to show off at work (the 2026 holiday
// potluck). 23 straight columns of WS2812B strip (60 a meter) run from a
// 13 11/16" wheel at the top to a 19 3/4" wheel at the bottom on a 4' 1"
// pole, all the way round, on a processor board with three output boards.
//
// It plays the MegaTree's scenes, sized for the little tree, in a showcase
// loop that changes every 30 to 60 seconds (kOfficeShow below), round and
// round from the moment it's powered on. There are no show hours and no wall
// clock: the office has no WiFi for it, and it doesn't need the DS3231 to
// have the time. It's the show's firmware all the same (core 1, the self
// heal, the log that survives a reboot), just with a playlist in place of
// the schedule (ShowDirector::setPlaylist).
//
// Spread the 23 columns evenly round the wheels if you can; on wheels
// drilled for 24, leave the empty hole at the back.
//
// The canvas is the MegaTree's way round: one row per column of strip, x up
// it from the bottom, y the column, in the order they're wired (GP0 first).
//
// Over USB serial (? lists them): S status, J skip to the next scene, G n
// hold scene n, N carry on, B n brightness, F Santa flies now, P 1 / P 2 Snake or Tetris, W rainbow Leap, O strand colors, X and U
// to try the tree mirrored or upside down.
#include <stdio.h>

#include <algorithm>
#include <vector>

#include "ArcadeScene.h"
#include "ArrayColorMap.h"
#include "Canvas.h"
#include "ClassicLights.h"
#include "ConeGrid.h"
#include "Fireworks2D.h"
#include "FreshColors.h"
#include "Icicles.h"
#include "LeapColors.h"
#include "NewYearScene.h"
#include "Marquees.h"
#include "RotatingColumns.h"
#include "RotatingRows.h"
#include "SantaFlight.h"
#include "ShowDirector.h"
#include "ShowTime.h"
#include "ShowTreeAnimator.h"
#include "Spiral.h"
#include "Sprinkle.h"
#include "Starlight.h"
#include "Strip.h"
#include "SweepingBands.h"
#include "SwirlColors.h"
#include "TakeTurns.h"
#include "TreeGreetings.h"
#include "TwinkleFox.h"
#include "pico/rand.h"
#include "pico/stdlib.h"

using namespace show;

// How many columns of strip, and the first one's GPIO (the processor
// board's outputs are GP0-31: three output boards are outputs 1-24). 23 is
// all the strip there was (Steve 2026-12-14); the 24th hole stays empty.
#ifndef OFFICE_STRANDS
#define OFFICE_STRANDS 23
#endif
#ifndef START_PIN
#define START_PIN 0
#endif
// Pixels in each column that show, from the bottom wheel to the top one:
// 92. The strips are 100 (a roll of 299 made three, one patched to 100),
// but their last 8 fold over the top wheel (Steve 2026-12-16), so they're
// left dark and the scenes, Icicles above all, fit the 92 that show.
// -DOFFICE_PX=90, say.
#ifndef OFFICE_PX
#define OFFICE_PX 92
#endif
// 1 if the strips are fed from the top wheel (pixel 1 at the top), 0 if from
// the bottom. U tries the other way without a rebuild.
#ifndef OFFICE_TOP_FED
#define OFFICE_TOP_FED 0
#endif
// 1 to number the columns the other way round the tree: if Greetings'
// letters come out backwards. X tries it without a rebuild.
#ifndef OFFICE_MIRROR
#define OFFICE_MIRROR 0
#endif
// The column at the front, from 0 (strip 1): the games are centered on it.
#ifndef OFFICE_FRONT
#define OFFICE_FRONT (OFFICE_STRANDS / 2)
#endif
// It's indoors, at a desk, people a few feet away, on a 5 V supply: the
// MegaTree's 32 is plenty. B n changes it until a reboot.
// Where each column's strip starts to show, counted from its first pixel:
// the bottom 2 pixels of every strip are under the zip ties that strap it
// down (Steve 2026-12-16). Icicles land just above them, like the MegaTree's
// kTreeBottom (show/include/TreeBottoms.h). -DOFFICE_BOTTOM=n sets every
// column; the table it fills (kOfficeBottom, in main()) is one a column, so
// a column can differ. The games and the greetings already
// sit well above it.
#ifndef OFFICE_BOTTOM
#define OFFICE_BOTTOM 2
#endif

#ifndef BRIGHTNESS
#define BRIGHTNESS 24
#endif
// The strips are green-red-blue (GRB): all_strands, which sends red-green-
// blue, lit them red with green ticks in place of green with red ones
// (Steve 2026-12-14). OGRB sends green first.
#ifndef OFFICE_COLOR_ORDER
#define OFFICE_COLOR_ORDER ColorOrder::OGRB
#endif
#define FPS 40

// The tree's shape, for the pictures. The columns are 2.7" apart at the
// bottom (19.75" round, 23 of them) and 1.87" at the top (13.69"), and the
// pixels 0.656" apart up the strip (60 a meter), so a gap between two
// columns is about 4.1 pixels at the bottom. The columns would meet (if the
// tree went on up as a cone) about 238 pixels up: it's nearly a cylinder.
constexpr float kPxPerStrandAtBottom = 3.14159f * 19.75f / OFFICE_STRANDS / 0.656f;
constexpr float kApexPx = OFFICE_PX * 9.875f / (9.875f - 6.84f);

//
// The showcase loop: every scene, short, round and round (Steve wanted it
// to change more often than the lawn show's 2 to 6 minutes for a lunch
// time demo). Santa flies over Hearth 6 seconds in. No Santa's face: the
// columns are too far apart for it to read (Steve 2026-12-16). In its place
// red and green Swirl, a rainbow Leap and rainbow rotating columns
// (REEL_ALT picks the second Swirl and the columns alone; REEL_RAINBOW
// makes Leap's colors a rainbow). Candy cane's alternate is stripes of two
// colors turning round the tree (PairRows), twice a loop since Steve loves
// them. Classic's alternate is fireworks (OfficeFireworks), twice a loop.
// No Greetings: the letters don't read at the office tree's size (Steve
// 2026-12-17).
static const ReelScene kOfficeShow[] = {
    {HEARTH, 45, 0},
    {CLASSIC, 30, 0},
    {SWIRL, 45, 0},
    {CANDY_CANE, 45, REEL_SNAKE},
    {ICICLES, 40, 0},
    {LEAP, 30, REEL_RAINBOW},
    {CLASSIC, 35, REEL_ALT},
    {SWIRL, 40, REEL_ALT},
    {LEAP2, 40, 0},
    {CANDY_CANE, 40, REEL_ALT},
    {CANDY_CANE, 30, 0},
    {LEAP2, 30, REEL_ALT | REEL_RAINBOW},
    {CANDY_CANE, 45, REEL_TETRIS},
    {LEAP, 30, 0},
    {CANDY_CANE, 40, REEL_ALT},
    {CLASSIC, 35, REEL_ALT},
};
constexpr int kOfficeShowLen = sizeof(kOfficeShow) / sizeof(kOfficeShow[0]);

#define SANTA_FIRST_S 6
#define SANTA_EVERY_S 60

/// @brief The canvas, which can be numbered the other way round the tree or
/// turned upside down, for X and U.
class OfficeCanvas : public Canvas {
    std::vector<Strip*> strips;
    bool topFed = OFFICE_TOP_FED;
    bool mirrored = OFFICE_MIRROR;

   public:
    explicit OfficeCanvas(uint width) : Canvas(width) {}

    void addStrand(Strip* s) {
        strips.push_back(s);
        renderer.add(s);
    }

    /// @brief Lays the rows out over the strips as topFed and mirrored say.
    void layout() {
        for (Row* r : rows) {
            delete r;
        }
        rows.clear();
        int n = (int)strips.size();
        for (int i = 0; i < n; i++) {
            Strip* s = strips[mirrored ? n - 1 - i : i];
            rows.push_back(new Row(s, 0, width,
                                   topFed ? StripDirection::BACKWARDS
                                          : StripDirection::FORWARDS,
                                   this));
        }
    }

    bool flip() {
        topFed = !topFed;
        layout();
        return topFed;
    }

    bool mirror() {
        mirrored = !mirrored;
        layout();
        return mirrored;
    }
};

static OfficeCanvas* officeCanvas = nullptr;

static bool officeCommand(const char* cmd) {
    switch (*cmd) {
        case 'X':
        case 'x': {
            bool m = officeCanvas->mirror();
            printf("Columns numbered %s round the tree (until a reboot; build "
                   "with -DOFFICE_MIRROR=%d to keep it)\n",
                   m ? "backwards" : "forwards", m ? 1 : 0);
            return true;
        }
        case 'U':
        case 'u': {
            bool t = officeCanvas->flip();
            printf("Pixel 1 at the %s (until a reboot; build with "
                   "-DOFFICE_TOP_FED=%d to keep it)\n",
                   t ? "top" : "bottom", t ? 1 : 0);
            return true;
        }
        default:
            return false;
    }
}

/// @brief Stripes of two colors turning round the tree (RotatingRows), the
/// pair picked at random each time the scene starts: red and white, red and
/// green, blue and white, or green and gold (Steve 2026-12-16).
class PairRows : public Animation {
    ArrayColorMap pair;
    uint8_t slots[2] = {0, 1};
    RotatingRows rows;

   public:
    PairRows(Canvas* canvas, uint8_t rowWidth, int fps)
        : Animation(canvas, nullptr, 0),
          pair({RGB::Red, RGB::White}),
          rows(canvas, &pair, 2, slots, rowWidth) {
        rows.setFPS(fps);
    }

    int getFPS() override { return rows.getFPS(); }
    void startClock(uint64_t now) override {
        Animation::startClock(now);
        rows.startClock(now);
    }
    void init() override {
        static const RGB kPairs[][2] = {
            {RGB::Red, RGB::White},
            {RGB::Red, RGB::Green},
            {RGB(0, 60, 255), RGB::White},
            {RGB::Green, RGB(213, 181, 52)},
        };
        constexpr uint32_t kN = sizeof(kPairs) / sizeof(kPairs[0]);
        uint32_t h = (uint32_t)(startUs / 1000000) * 2654435761u;
        h ^= h >> 15;
        h *= 0x2c1b3c6du;
        h ^= h >> 12;
        const RGB* p = kPairs[h % kN];
        pair.setColor(0, p[0]);
        pair.setColor(1, p[1]);
        rows.init();
    }
    void setFrameTime(uint64_t now) override {
        Animation::setFrameTime(now);
        rows.setFrameTime(now);
    }
    bool step() override { return rows.step(); }
    void finish() override { rows.finish(); }
};

/// @brief Fireworks (PicoLEDs' Fireworks2D, as at the MegaTree's New Year)
/// bursting round the tree: drawn on a sky in RAM, a column of it per
/// column of strip and kSkyRows rows about as tall as the columns are apart,
/// so bursts come out round, then stretched up the strips.
class OfficeFireworks : public Animation {
    static constexpr int kSkyRows = 28;
    static constexpr int kFps = 30;
    show::MemoryCanvas sky;
    Fireworks2D fireworks;
    uint32_t owedUs = 0;

   public:
    explicit OfficeFireworks(Canvas* canvas)
        : Animation(canvas, nullptr),
          sky(OFFICE_STRANDS, kSkyRows),
          // A shell about every 1.3 s, a few in the air at once.
          fireworks(&sky, 40, 4, 400) {}

    int getFPS() override { return 0; }
    void init() override {
        sky.fill(RGB::Black);
        fireworks.init();
        owedUs = 0;
    }
    bool step() override {
        aw.start();
        uint32_t period = 1000000 / kFps;
        owedUs += getFrameUs();
        for (int n = 0; owedUs >= period && n < 4; n++) {
            owedUs -= period;
            fireworks.step();
        }
        if (owedUs >= period) {
            owedUs = 0;
        }
        //
        // Each pixel up a strip takes the sky at its height, blended between
        // the rows either side; the zip-tied bottom stays dark.
        for (int x = 0; x < OFFICE_PX; x++) {
            float u = (float)(x - OFFICE_BOTTOM) * (kSkyRows - 1) /
                      (float)(OFFICE_PX - 1 - OFFICE_BOTTOM);
            if (u < 0) {
                for (int s = 0; s < OFFICE_STRANDS; s++) {
                    canvas->set(x, s, RGB::Black);
                }
                continue;
            }
            int row = (int)u;
            uint8_t f = (uint8_t)((u - (float)row) * 255);
            for (int s = 0; s < OFFICE_STRANDS; s++) {
                canvas->set(x, s, sky.get(s, row).lerp8(sky.get(s, row + 1), f));
            }
        }
        aw.finish();
        return true;
    }
};

/// @brief A flat grid of cells one column wide, centered on the front, for
/// the games: rows as tall as fit the strip.
static arcade::ConeGrid::Shape gameGrid(int cols, int rows, float rowPx,
                                        int gapFromPx) {
    arcade::ConeGrid::Shape s;
    s.cols = cols;
    s.rows = rows;
    s.strandsPerCol = 1;
    s.firstStrand = OFFICE_FRONT - cols / 2;
    s.bottomPx = (int)((OFFICE_PX - rows * rowPx) / 2);
    s.gapFromPx = gapFromPx;
    // A cone so tall it's flat: every row rowPx high.
    s.height = 100000;
    s.pxPerUnitAtBottom = rowPx;
    return s;
}

// Snake on 16 columns by 28 rows of 2 or 3 pixels; Tetris in a well 10
// columns wide and 20 deep, rows of 3 pixels with the top one dark.
static const arcade::ConeGrid snakeGrid(
    gameGrid(arcade::TreeSnake::kCols, arcade::TreeSnake::kRows,
             (OFFICE_PX - 8) / (float)arcade::TreeSnake::kRows, 1000));
static const arcade::ConeGrid tetrisGrid(gameGrid(
    arcade::TreeTetris::kCols, arcade::TreeTetris::kDepth,
    (float)((OFFICE_PX - 6) / arcade::TreeTetris::kDepth), 3));

static_assert(OFFICE_PX >= 70 && OFFICE_PX <= 255,
              "The games need about 70 pixels up the strip");
static_assert(OFFICE_STRANDS >= 18,
              "Snake needs 16 columns and Tetris 12 (with its walls)");

int main() {
    stdio_init_all();
    sleep_ms(2000);
    printf("ShowOfficeTree: %d columns on GP%d-GP%d, %d pixels each\n",
           OFFICE_STRANDS, START_PIN, START_PIN + OFFICE_STRANDS - 1,
           OFFICE_PX);

    //
    // Core 1 first, as in every show firmware: it powers the radio down (or
    // up) and claims its PIO state machine before the LEDs claim theirs.
    TimeService::start();

    OfficeCanvas canvas(OFFICE_PX);
    for (int i = 0; i < OFFICE_STRANDS; i++) {
        Strip* s = new Strip(START_PIN + i, OFFICE_PX);
        s->setColorOrder(OFFICE_COLOR_ORDER);
        canvas.addStrand(s);
    }
    canvas.layout();
    canvas.setBrightness(BRIGHTNESS);
    canvas.setup();
    canvas.clear();
    canvas.show();
    officeCanvas = &canvas;

    ArrayColorMap xmasColors({
        RGB::Red,
        RGB::Green,
        RGB::Blue,
        RGB::White,
        RGB(213, 181, 52),  // Gold
    });
    uint8_t rwColors[] = {0, 3};

    ShowDirector director;
    director.setPlaylist(kOfficeShow, kOfficeShowLen, get_rand_32());
    director.setExtraCommands(
        officeCommand,
        "  X    number the columns the other way round the tree (if the\n"
        "       greetings read backwards)\n"
        "  U    turn the tree upside down (if pixel 1 is at the top)\n");
    ShowTreeAnimator tree(&canvas, director, BRIGHTNESS, FPS);

    //
    // Hearth: the calm gold glow with warm white glints and a few purple
    // ones, and Santa's sleigh flying round the tree 6 seconds in.
    Starlight starlight(&canvas);
    Sprinkle hearth(&canvas, &starlight, RGB(150, 0, 255), 3);
    santa::FlightShape flight;
    flight.strands = OFFICE_STRANDS;
    flight.height = OFFICE_PX;
    flight.apexPx = kApexPx;
    flight.pxPerStrandAtBottom = 0.9f * kPxPerStrandAtBottom;
    flight.baseX = (OFFICE_PX - 50) / 2.0f;
    flight.rise = 12;
    flight.wave = 3;
    flight.waveStrands = 12;
    SantaFlight santaOverHearth(&canvas, &hearth,
                                SANTA_FIRST_S * kUsPerSecond,
                                SANTA_EVERY_S * kUsPerSecond, flight);
    tree.setSanta(HEARTH, &santaOverHearth);

    ClassicLights classic(&canvas, ClassicLights::Multicolor,
                          ClassicMode::SLO_GLO);
    tree.set(CLASSIC, &classic);
    OfficeFireworks fireworks(&canvas);
    tree.setAlternate(CLASSIC, &fireworks, "Fireworks");

    //
    // Swirl: six bands all round (two of each color in view at once),
    // turning a band every 1.25 s.
    SwirlColors swirlColors;
    SweepingBands::Shape swirlShape;
    swirlShape.bands = 6;
    swirlShape.secondsPerBand = 1.25f;
    SweepingBands swirl(&canvas, &swirlColors, swirlShape);
    tree.set(SWIRL, &swirl);
    //
    // And a second Swirl, red and green all the way, turning the other way.
    BandColors redGreen(kSwirlSecondsPerSet, kSwirlBlendSeconds,
                        kSwirlSoftness, kSwirlSeam);
    redGreen.add({RGB::Red, RGB::Green});
    SweepingBands::Shape redGreenShape = swirlShape;
    redGreenShape.secondsPerBand = -1.25f;
    SweepingBands redGreenSwirl(&canvas, &redGreen, redGreenShape);
    tree.setAlternate(SWIRL, &redGreenSwirl, "Red/green swirl");

    //
    // Icicles: each drop lands on the first pixel above the zip ties and
    // splashes out a few columns either side.
    static uint16_t kOfficeBottom[OFFICE_STRANDS];
    for (int i = 0; i < OFFICE_STRANDS; i++) {
        kOfficeBottom[i] = OFFICE_BOTTOM;
    }
    ArrayColorMap icicleMap(8);
    Icicles icicles(&canvas, &icicleMap, 8, 8, RGB(255, 255, 255));
    icicles.setBottoms(kOfficeBottom, OFFICE_STRANDS);
    tree.set(ICICLES, &icicles);

    //
    // Leap: two spirals 8 pixels deep, one winding up the tree and one down,
    // in freshly picked colors (or a rainbow) each time.
    LeapColors leapColors(&director);
    uint8_t leapSlots[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
                           10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
    Spiral spiralUp(&canvas, leapColors.solid(8, 0), OFFICE_PX / 2, 0, 8,
                    leapSlots, 8, OFFICE_STRANDS);
    spiralUp.setDirection(Direction::UP);
    Spiral spiralDown(&canvas, leapColors.solid(8, 1), 0,
                      canvas.getHeight() - 1, 8, leapSlots, 8, OFFICE_STRANDS);
    spiralDown.setDirection(Direction::DOWN);
    //
    // 20% slower than the MegaTree's 50 steps a second (Steve 2026-12-16).
    spiralUp.setFPS(40);
    spiralDown.setFPS(40);
    MultiAnimation spirals(&canvas, nullptr);
    spirals.add(&spiralUp);
    spirals.add(&spiralDown);
    FreshColors leap(&canvas, &leapColors, &spirals);
    tree.set(LEAP, &leap);

    //
    // Leap2: 20 s of stripes two columns wide turning round the tree, then
    // 20 s of bands 6 pixels deep running up it.
    RotatingRows leap2Rows(&canvas, leapColors.cycle(12, {4}), 12, leapSlots,
                           2);
    leap2Rows.setFPS(8);
    RotatingColumns leap2Bands(&canvas, leapColors.cycle(12, {4}), 12,
                               leapSlots, 6);
    leap2Bands.setFPS(20);
    TakeTurns leap2Turns(&canvas, &leap2Rows, &leap2Bands, 20);
    FreshColors leap2(&canvas, &leapColors, &leap2Turns);
    tree.set(LEAP2, &leap2);
    //
    // Rainbow rotating columns: Leap2's bands running up the tree alone, in
    // the rainbow (the entry is flagged REEL_RAINBOW).
    FreshColors rainbowColumns(&canvas, &leapColors, &leap2Bands);
    tree.setAlternate(LEAP2, &rainbowColumns, "Rainbow columns");

    //
    // Candy cane: red and white stripes 8 pixels deep, climbing 2 pixels a
    // column round the tree.
    Marquees candyCane(&canvas, &xmasColors, 2, rwColors, 8, RIGHT,
                       canvas.getHeight());
    candyCane.setFPS(15);
    tree.set(CANDY_CANE, &candyCane);
    //
    // Rotating rows: stripes two columns wide turning round the tree, in a
    // pair of colors picked each time.
    // 6 steps a second: 8 was a bit fast (Steve 2026-12-17).
    PairRows pairRows(&canvas, 2, 6);
    tree.setAlternate(CANDY_CANE, &pairRows, "Rotating rows");

    //
    // Greetings round the tree, a column of a letter per column of strip,
    // the letters 4 pixels a row (28 tall) in the middle of the strips.
    int scale = OFFICE_PX >= 60 ? 4 : 3;
    TreeGreetings greetings(&canvas, (OFFICE_PX - 7 * scale) / 2, scale,
                            250000, 6);
    greetings.add("MERRY CHRISTMAS", RGB::Red);
    greetings.add("HAPPY HOLIDAYS", RGB::Green);
    greetings.add("SEASON'S GREETINGS", RGB(213, 181, 52));
    greetings.add("HAPPY NEW YEAR", RGB::White);
    tree.set(GREETINGS, &greetings);

    //
    // A snowy night of white, ice blue and warm white twinkles on dark blue,
    // behind the games.
    ArrayColorMap snowColors({
        RGB(255, 255, 255),
        RGB(150, 190, 255),
        RGB(255, 190, 110),
    });
    TwinkleFox snowTwinkles(&canvas, 3, 4);
    snowTwinkles.addPalette(&snowColors);
    snowTwinkles.setBackground(RGB(0, 8, 45));

    ArcadeScene arcade(&canvas, &snowTwinkles, &snakeGrid, &tetrisGrid);
    tree.setArcade(&arcade);

    director.printHelp();
    while (true) {
        tree.step();
        if (tree.getFrameCount() % 2400 == 0) {
            tree.printStats();
        }
    }
}
