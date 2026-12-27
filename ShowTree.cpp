//
// The MegaTree's part of the Christmas show, with the star topper.
//
// Every prop runs the same schedule (show/include/ShowSchedule.h): a 24
// minute loop of scenes that starts at lights on, 4:30, and runs until 11 pm
// Eastern, fading through black between scenes. Each prop works
// out the scene from the time of day, so they change together without
// talking to each other. Core 1 keeps the time: the DS3231, corrected from an
// internet time server (NTP) over WiFi every few hours. See show/README.md.
//
// WiFi details go in show/wifi_secrets.cmake (not in git), see the README.
//
// Over USB serial: S status, A run all the time (daytime testing), G n go to
// scene n, N back to normal, T NTP now, M [n] menorah now (with n candles),
// F Santa and his reindeer fly across now, C the Citgo sign now, H Santa's
// face now, P [1|2] Snake or Tetris now, Y [n] New Year's Eve dry run (n
// seconds before midnight).
#include <stdio.h>

#include <vector>

#include "ArcadeScene.h"
#include "ArrayColorMap.h"
#include "Canvas.h"
#include "CitgoScene.h"
#include "ClassicLights.h"
#include "Icicles.h"
#include "Marquees.h"
#include "Menorah.h"
#include "NewYearScene.h"
#include "Pinwheel.h"
#include "PointChase.h"
#include "RingChase.h"
#include "RotatingColumns.h"
#include "RotatingRows.h"
#include "Shockwave.h"
#include "SantaFaceScene.h"
#include "SantaFlight.h"
#include "Sprinkle.h"
#include "ColorWipe.h"
#include "FreshColors.h"
#include "LeapColors.h"
#include "ShowDirector.h"
#include "ShowTime.h"
#include "ShowTreeAnimator.h"
#include "Spiral.h"
#include "Starlight.h"
#include "Strip.h"
#include "SweepingBands.h"
#include "TakeTurns.h"
#include "SwirlColors.h"
#include "Topper.h"
#include "TreeBottoms.h"
#include "TreeGreetings.h"
#include "TopperStarlight.h"
#include "TwinkleFox.h"
#include "pico/stdlib.h"

using namespace show;

// The LED processor board's outputs are GPIO0-31, the whole tree.
#define NUM_STRIPS 32
#define START_PIN 0
#define STRIP_LEN 200
// Each strand runs straight from the base ring to the top, pixel 0 at the
// bottom, so each one is a single canvas row: x runs up the strand from the
// bottom, and y is the strand number, left to right from the street. (A
// width of 100 split every strand into two rows as if it were folded, which
// mirrored the top half of every effect into chevrons.)
#define CANVAS_WIDTH STRIP_LEN
static_assert(NUM_STRIPS == kTreeStrands, "TreeBottoms.h has one entry per strand");
#define BRIGHTNESS 32
#define FPS 40
// Hearth's purple glints: how many start a second across the tree, against
// Starlight's 30 warm white ones, so 20-odd are showing at any moment.
#define HEARTH_PURPLE_PER_S 10
#define HEARTH_PURPLE RGB(150, 0, 255)

// The topper is on its own output: GPIO35, on J2 (pin 2) on the v1
// processor board, through a spare output board. Set SHOW_TOPPER to 0 to run
// the tree alone.
#ifndef SHOW_TOPPER
#define SHOW_TOPPER 1
#endif
#define TOPPER_PIN 35

// Santa's sleigh and reindeer fly across the Hearth glow this many seconds
// into Hearth, and again every SANTA_EVERY_S seconds after (1:00, 3:00 and
// 5:00 of its 6 minutes). Each flight takes about 25 seconds. Set
// SANTA_FIRST_S to -1 for flights only on F.
#ifndef SANTA_FIRST_S
#define SANTA_FIRST_S 60
#endif
#ifndef SANTA_EVERY_S
#define SANTA_EVERY_S 120
#endif
#define TOPPER_BRIGHTNESS 32

int main() {
    stdio_init_all();
    //
    // Give the laptop a moment to open the USB port.
    sleep_ms(2000);
    printf("ShowTree: %d strips on GP%d-GP%d, %d pixels each%s\n", NUM_STRIPS,
           START_PIN, START_PIN + NUM_STRIPS - 1, STRIP_LEN,
           SHOW_TOPPER ? ", topper on GP35" : "");

    //
    // The radio first: it has to claim its PIO state machine before the
    // LEDs claim theirs.
    TimeService::start();

    Canvas canvas(CANVAS_WIDTH);
    for (int i = 0; i < NUM_STRIPS; i++) {
        Strip* s = new Strip(START_PIN + i, STRIP_LEN);
        s->setColorOrder(ColorOrder::ORGB);
        canvas.add(s);
    }
    canvas.setBrightness(BRIGHTNESS);
    canvas.setup();
    canvas.clear();
    canvas.show();

    ArrayColorMap xmasColors({
        RGB::Red,
        RGB::Green,
        RGB::Blue,
        RGB::White,
        RGB(213, 181, 52),  // Gold
    });
    uint8_t rwColors[] = {0, 3};
    uint8_t rgwColors[] = {0, 1, 3};
    uint8_t goldColors[] = {4};

    ShowDirector director;
    ShowTreeAnimator tree(&canvas, director, BRIGHTNESS, FPS);

    //
    // Hearth: the calm gold glow with warm white glints, a few purple ones
    // (Lisa's favorite color, Jacob's idea), and Santa.
    Starlight starlight(&canvas);
    Sprinkle hearth(&canvas, &starlight, HEARTH_PURPLE,
                    HEARTH_PURPLE_PER_S);
    //
    // Now and then the glow dims and Santa's sleigh, with Rudolph and Dasher,
    // flies across it from right to left, climbing as it goes, with gold
    // sparkles trailing behind (show/include/SantaTeam.h). F sends him now.
    SantaFlight santaOverHearth(&canvas, &hearth,
                                SANTA_FIRST_S * kUsPerSecond,
                                SANTA_EVERY_S * kUsPerSecond);
    tree.setSanta(HEARTH, &santaOverHearth);

    //
    // Classic: old-fashioned multicolor bulbs on slo-glo.
    ClassicLights classic(&canvas, ClassicLights::Multicolor,
                          ClassicMode::SLO_GLO);
    tree.set(CLASSIC, &classic);

    //
    // Swirl: broad bands that wind up the tree and slowly turn, red and
    // white, then red and green (show/include/SwirlColors.h). Two of each
    // color across the strands, each sweeping 1.6 bands round from the
    // bottom to the top, one band width every 1.25 seconds (4 was too slow to
    // see turning from the street, Steve 2026-12-01, and 2 still a bit slow,
    // 2026-12-02).
    SwirlColors swirlColors;
    SweepingBands::Shape swirlShape;
    swirlShape.secondsPerBand = 1.25f;
    SweepingBands swirl(&canvas, &swirlColors, swirlShape);
    tree.set(SWIRL, &swirl);

    //
    // Icicles: white icicles dripping down the tree. Each drop lands on the
    // first pixel off the ground on its strand (show/include/TreeBottoms.h)
    // and splashes out a few strands either side, fading as it goes.
    ArrayColorMap icicleMap(8);
    // Icicles halves the color for each step from the drip to the icicle body,
    // so start at full white: the body comes out at a quarter of it.
    Icicles icicles(&canvas, &icicleMap, 10, 12, RGB(255, 255, 255));
    icicles.setBottoms(kTreeBottom, kTreeStrands);
    tree.set(ICICLES, &icicles);

    //
    // Leap and Leap2 take fresh colors every time they play
    // (show/include/LeapColors.h): a few Christmas colors at random, led by
    // red or green, or now and then a rainbow, the same pick on every prop.
    // W shows the rainbow now.
    LeapColors leapColors(&director);
    uint8_t leapSlots[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
                           10, 11, 12, 13, 14, 15, 16, 17, 18, 19};

    //
    // Leap: two spirals winding up and down the tree while the ball leaps
    // along the arches, the first two picked colors (red and green, say), or
    // a rainbow each.
    // Each spiral is a band 20 pixels deep that climbs one pixel per strand
    // across all 32 strands, its color in 8 steps of 4 strands (all one
    // color but in a rainbow).
    Spiral spiralUp(&canvas, leapColors.solid(8, 0), 100, 0, 8, leapSlots, 20,
                    NUM_STRIPS);
    spiralUp.setDirection(Direction::UP);
    Spiral spiralDown(&canvas, leapColors.solid(8, 1), 0,
                      canvas.getHeight() - 1, 8, leapSlots, 20, NUM_STRIPS);
    spiralDown.setDirection(Direction::DOWN);
    MultiAnimation spirals(&canvas, nullptr);
    spirals.add(&spiralUp);
    spirals.add(&spiralDown);
    FreshColors leap(&canvas, &leapColors, &spirals);
    tree.set(LEAP, &leap);

    //
    // Leap2: stripes in four picked colors (red, green, white and gold, say).
    // First 30 s of stripes two strands wide turning round the tree (each
    // color 4 times across the 32 strands, or one rainbow across them), then
    // 30 s of bands 10 pixels deep running up it (each color 5 times up the
    // 200 pixels, or one rainbow up them).
    RotatingRows leap2Rows(&canvas, leapColors.cycle(16, {4}), 16, leapSlots,
                           2);
    leap2Rows.setFPS(8);
    RotatingColumns leap2Bands(&canvas, leapColors.cycle(20, {4}), 20,
                               leapSlots, 10);
    leap2Bands.setFPS(20);
    TakeTurns leap2Turns(&canvas, &leap2Rows, &leap2Bands, 30);
    FreshColors leap2(&canvas, &leapColors, &leap2Turns);
    tree.set(LEAP2, &leap2);

    //
    // Candy cane: a slow red and white marquee, one per strand, each 2
    // pixels further up than the one to its left, so the stripes climb
    // 64 pixels across the tree.
    Marquees candyCane(&canvas, &xmasColors, 2, rwColors, 25, RIGHT,
                       canvas.getHeight());
    candyCane.setFPS(15);
    tree.set(CANDY_CANE, &candyCane);

    //
    // Greetings: one line of upright letters 21 pixels tall, gliding right to
    // left across the strands, one greeting after another. Each strand is a
    // column of a letter, so about five letters show at a time. They sit high
    // up (from 110 pixels), where the strands are closer together and the
    // letters read better from the street (Steve 2026-12-02), and with 3
    // pixels a row, since a strand's width there is fewer pixels.
    TreeGreetings greetings(&canvas, 110, 3, 200000, 12);
    greetings.add("MERRY CHRISTMAS", RGB::Red);
    greetings.add("HAPPY HOLIDAYS", RGB::Green);
    greetings.add("JOYEUX NOEL", RGB::White);
    greetings.add("CHAG SAMEACH", RGB(0, 80, 255));
    greetings.add("FELIZ NAVIDAD", RGB::Red);
    greetings.add("SEASON'S GREETINGS", RGB(213, 181, 52));
    tree.set(GREETINGS, &greetings);

    //
    // Hanukkah (4 to 11 December 2026): a menorah takes Greetings' place, with
    // the shamash and that night's candles lit. M forces it, M n sets the
    // number of candles.
    Menorah menorah(&canvas);
    tree.setMenorah(&menorah);

    //
    // Citgo, a Boston nod: the Citgo sign over Kenmore Square in the middle
    // of the tree, the red neon triangle over blue CITGO letters on a white
    // panel, on green with warm white, gold and red twinkles all round it.
    // The neon lights up, holds and goes dark like the real sign's
    // (show/include/CitgoSign.h). C shows it now.
    ArrayColorMap citgoTwinkleColors({
        RGB(255, 190, 110),  // Warm white
        RGB(213, 181, 52),   // Gold
        RGB(230, 20, 10),    // Red
    });
    TwinkleFox citgoTwinkles(&canvas, 3, 4);
    citgoTwinkles.addPalette(&citgoTwinkleColors);
    citgoTwinkles.setBackground(RGB(0, 90, 15));
    CitgoScene citgo(&canvas, &citgoTwinkles);
    tree.set(CITGO, &citgo);

    //
    // Santa's face takes turns with the Citgo sign: Santa the first time
    // round each night (4:30), Citgo the next, and so on. A red hat with a
    // white trim and a pompom flopped over to the right, big red nose, rosy
    // cheeks and a white beard, on a snowy night of white, ice blue and warm
    // white twinkles on dark blue. It's big, to read from the street, so it
    // moves in place: the pompom shimmers, the nose glows, he winks, and
    // now and then he laughs, bouncing three times with his mouth open
    // (show/include/SantaFace.h). H shows it now.
    ArrayColorMap snowColors({
        RGB(255, 255, 255),  // White
        RGB(150, 190, 255),  // Ice blue
        RGB(255, 190, 110),  // Warm white
    });
    TwinkleFox snowTwinkles(&canvas, 3, 4);
    snowTwinkles.addPalette(&snowColors);
    snowTwinkles.setBackground(RGB(0, 8, 45));
    SantaFaceScene santaFace(&canvas, &snowTwinkles);
    tree.setSantaFace(&santaFace);

    //
    // About one Candy cane in 3, the tree plays Snake or Tetris instead,
    // playing itself, on the same snowy night (dimmed where the game is).
    // The games play on a rectangle of cells that are square from the
    // street, mapped onto the cone (show/include/ConeGrid.h): Snake on 16
    // columns of 2 strands by 28 rows, Tetris in a well 10 columns of 3
    // strands wide and 20 deep, with gold walls on the outside strands. P 1
    // and P 2 show them now.
    ArcadeScene arcade(&canvas, &snowTwinkles);
    tree.setArcade(&arcade);

    //
    // New Year's Eve: the show runs until a quarter past midnight, and the
    // tree leaves the loop for a countdown, one pixel off the ground going
    // dark a second from the top down (so it starts about 10:20 pm), then
    // the last minute's pulsing twinkles and seconds, the last ten seconds
    // zooming in, and at midnight a flash and fireworks, with the new year
    // over them (show/include/NewYearScene.h). Y is a dry run: Y alone jumps
    // to 11:59 pm on the 31st. On the heap: it's several KB (its street
    // geometry table and the fireworks' sky), and main()'s animations already
    // fill core 0's stack.
    NewYearScene* newYear = new NewYearScene(&canvas, kTreeBottom);
    tree.setNewYear(newYear);

#if SHOW_TOPPER
    //
    // HolidayCoro's 24" 3 row star: rings of 20, 30 and 40 nodes, innermost
    // first, all on one output.
    Strip topperStrip(TOPPER_PIN, 90);
    topperStrip.setColorOrder(ColorOrder::ORGB);
    Topper topper(&topperStrip, {20, 30, 40}, 0, TOPPER_BRIGHTNESS);
    //
    // How the real star is wired (Steve, with TopperOrder, 2026-11-23): every
    // ring starts at the bottom valley and runs anticlockwise as seen from
    // the front, so its first tip is the lower right one and its third the
    // top. Counting wire pixels from 1, the tips are 3/7/11/15/19 (inner),
    // 4/10/16/22/28 (middle) and 5/13/21/29/37 (outer). The bottom valley is
    // half way round from the top tip.
    for (uint ring = 0; ring < topper.getNumRings(); ring++) {
        topper.setRingStart(ring, topper.getRingSize(ring) / 2);
        topper.setRingReversed(ring, true);
    }
    topper.setup();
    topper.clear();
    topper.show();
    ShowTopper star(&topper, TOPPER_BRIGHTNESS);

    TopperStarlight topperStarlight(&topper);
    star.set(HEARTH, &topperStarlight);
    // A slow chase round the rings: once round every 8 seconds.
    RingChase ringChase(&topper, &xmasColors, 3, rgwColors, 273);
    star.set(CLASSIC, &ringChase);
    // A slow red, green and white pinwheel, curling like the tree's bands.
    Pinwheel swirlStar(&topper, &xmasColors, 3, rgwColors, 6, 96, -1);
    star.set(SWIRL, &swirlStar);
    uint8_t whiteColors[] = {3};
    ColorWipe whiteWipe(&topper, &xmasColors, 1, whiteColors, 45, 45);
    star.set(ICICLES, &whiteWipe);
    // Leap and Leap2: a pinwheel of five blades in the tree's picked colors,
    // or the rainbow.
    Pinwheel pinwheel(&topper, leapColors.cycle(5, {4}), 5, leapSlots, 5, 0,
                      2);
    star.set(LEAP, &pinwheel);
    star.set(LEAP2, &pinwheel);
    Pinwheel peppermint(&topper, &xmasColors, 2, rwColors, 10, 96, -2);
    star.set(CANDY_CANE, &peppermint);
    PointChase goldChase(&topper, &xmasColors, 1, goldColors, 10);
    star.set(GREETINGS, &goldChase);
    // Hanukkah, with the menorah: a slow blue and white chase round the
    // rings, once round every 8 seconds.
    ArrayColorMap hanukkahColors({RGB(0, 60, 255), RGB::White});
    uint8_t blueWhite[] = {0, 1};
    RingChase hanukkahStar(&topper, &hanukkahColors, 2, blueWhite, 273);
    star.setHanukkah(&hanukkahStar);
    // Citgo: a slow red, white and blue pinwheel.
    uint8_t rwbColors[] = {0, 3, 2};
    Pinwheel citgoStar(&topper, &xmasColors, 3, rwbColors, 6, 96, -1);
    star.set(CITGO, &citgoStar);
    // Santa's face: a slow red and white chase round the rings, like his
    // hat.
    RingChase santaFaceStar(&topper, &xmasColors, 2, rwColors, 273);
    star.setSantaFace(&santaFaceStar);
    // New Year's Eve: the calm glints through the countdown, then bursts of
    // gold, white, red, green and blue racing out from the middle.
    uint8_t burstColors[] = {4, 3, 0, 1, 2};
    Shockwave fireworkStar(&topper, &xmasColors, 5, burstColors, 50, 10,
                           210, 12);
    star.setNewYear(&topperStarlight, &fireworkStar);
    tree.setTopper(&star);
#endif

    //
    // The phone page, http://showtree.local/ (WiFi builds).
    director.serveWebPage("MegaTree");
    //
    // And a light in Home Assistant (builds with an MQTT broker).
    director.serveHomeAssistant("MegaTree");
    director.printHelp();
    while (true) {
        tree.step();
        if (tree.getFrameCount() % 2400 == 0) {
            tree.printStats();
        }
    }
}
