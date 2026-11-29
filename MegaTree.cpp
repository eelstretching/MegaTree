#include <ColorBars.h>
#include <FadingBars.h>
#include <RandomAnimator.h>
#include <RotRandColumns.h>
#include <RotRandRows.h>
#include <RotatingColumns.h>
#include <RotatingRows.h>
#include <TimedAnimation.h>
#include <stdlib.h>

#include <string>

#include "Animator.h"
#include "ArrayColorMap.h"
#include "BarberPole.h"
#include "Bouncer.h"
#include "Canvas.h"
#include "ColorCone.h"
#include "Icicles.h"
#include "LinesFill.h"
#include "Marquees.h"
#include "Spiral.h"
#include "Starlight.h"
#include "Strip.h"
#include <ScrollTexts.h>
#include <FontTwoP.h>

#include "colorutils.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "pico/printf.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"
#include "pico/types.h"

#include "status_lights.hpp"


// The universal-strip-controller's and the LED processor board's LED outputs
// are GPIO0-31. (The Pico build started at 2 to stay off UART0; these boards'
// UART is on GPIO36/37.) The processor board drives the whole tree, all four
// shrouds; outputs with nothing plugged in do no harm.
#ifndef NUM_STRIPS
#ifdef LED_PROCESSOR_BOARD
#define NUM_STRIPS 32
#else
#define NUM_STRIPS 10
#endif
#endif
#define START_PIN 0
#define STRIP_LEN 200
// One canvas row per straight strand, x running up from the bottom.
#define CANVAS_WIDTH STRIP_LEN
#define BRIGHTNESS 32
#define FPS 30

int main() {
    stdio_init_all();

    //
    // Blink the board's first status light to show we're alive. (The SDK's
    // pico_status_led can't be used here: on this board it drives the status
    // lights with the SDK's own ws2812 PIO program, whose header name clashes
    // with PicoLEDs' generated ws2812.pio.h.)
#ifdef USC_STATUS_LIGHT_COUNT
    StatusLights lights(PICO_DEFAULT_WS2812_PIN, USC_STATUS_LIGHT_COUNT);
    lights.begin();
    for (int i = 0; i < 5; i++) {
        lights.set(0, RGB::Green);
        lights.update();
        sleep_ms(500);
        lights.off(0);
        lights.update();
        sleep_ms(500);
    }
#else
    //
    // No status lights on this board (the processor board's only LED is on
    // the radio): give the laptop a moment to open the USB port instead.
    sleep_ms(2000);
#endif
    printf("MegaTree: %d strips on GP%d-GP%d, %d pixels each\n", NUM_STRIPS,
           START_PIN, START_PIN + NUM_STRIPS - 1, STRIP_LEN);

    //
    // A canvas made out of strips.
    Strip* strips[NUM_STRIPS];
    int ns = NUM_STRIPS;
    int pin = START_PIN;
    int pins[NUM_STRIPS];
    for (int i = 0; i < ns; i++) {
        pins[i] = pin;
        //
        // First strip is a little short at the moment.
        strips[i] = new Strip(pin++, STRIP_LEN);
        strips[i]->setColorOrder(ColorOrder::ORGB);
    }

    ArrayColorMap xmasColors({
        RGB::Red,
        RGB::Green,
        RGB::Blue,
        RGB::White,
        RGB(213, 181, 52),  // Gold
        RGB::Purple,
        RGB::Orange,
        RGB::Silver,
        RGB(255, 20, 20),    // Bright Red
        RGB(28, 191, 38),    // Vibrant Green
        RGB(0, 33, 111),     // Navy
        RGB(255, 252, 245),  // Warm White
        RGB::Yellow,
        RGB(242, 18, 18),  // Deep Red
        RGB::FairyLightNCC,
    });

    uint8_t rColors[] = {0};
    uint8_t gColors[] = {1};
    uint8_t rgColors[] = {0, 1};
    uint8_t rwColors[] = {0, 3};
    uint8_t rgwColors[] = {0, 1, 3};
    uint8_t rgbwColors[] = {0, 1, 2, 3};
    uint8_t rgbwgColors[] = {0, 1, 2, 3, 4};

    Canvas canvas(CANVAS_WIDTH);
    for (int i = 0; i < ns; i++) {
        canvas.add(strips[i]);
    }
    canvas.setBrightness(BRIGHTNESS);
    canvas.setup();
    canvas.clear();
    canvas.show();

    RandomAnimator animator(&canvas, FPS);

    ColorCone cone(&canvas, &xmasColors);
    cone.setName("Cone");
    animator.addTimed(&cone, 10000);

    //
    // A calm gold glow with slow warm-white glints, given a long turn since
    // it's meant to be restful.
    Starlight starlight(&canvas);
    starlight.setName("Starlight");
    animator.addTimed(&starlight, 60000);

    Marquees fancyMarq(&canvas, &xmasColors, 5, rgbwgColors, 20, RIGHT,
                       canvas.getHeight());
    fancyMarq.setName("FMarq");
    animator.addTimed(&fancyMarq, 30000);

    Marquees rwMarq(&canvas, &xmasColors, 2, rwColors, 25, RIGHT,
                    canvas.getHeight());
    rwMarq.setName("RWMarq");
    animator.addTimed(&rwMarq, 30000);

    Marquees rgMarq(&canvas, &xmasColors, 2, rgColors, 25, RIGHT,
                    canvas.getHeight());
    rgMarq.setName("RGMarq");
    animator.addTimed(&rgMarq, 30000);

    LinesFill lfu(&canvas, &xmasColors, 5, rgbwgColors, UP, 1);
    lfu.setName("LFU");
    lfu.setGap(6);
    animator.addTimed(&lfu, 15000);

    LinesFill lfd(&canvas, &xmasColors, 5, rgbwgColors, DOWN, 1);
    lfd.setName("LFD");
    lfd.setGap(7);
    animator.addTimed(&lfd, 15000);

    Spiral sp1(&canvas, &xmasColors, 0, 0, 4, rgbwColors, 10, 25);
    sp1.setName("Spiral1");
    animator.addTimed(&sp1, 10000);

    Spiral sp2(&canvas, &xmasColors, 0, 0, 1, rwColors, 10, 25);
    sp2.setName("Spiral2");
    animator.addTimed(&sp2, 10000);

    Spiral sp3(&canvas, &xmasColors, 0, 0, 2, rgColors, 10, 25);
    sp3.setName("Spiral3");
    animator.addTimed(&sp3, 10000);

    Spiral spired(&canvas, &xmasColors, 20, 0, 1, rColors, 10, 25);
    spired.setName("SpiralRed");
    spired.setDirection(Direction::UP);

    Spiral spigreen(&canvas, &xmasColors, 0, canvas.getHeight() - 1, 1,
                    gColors, 10, 25);
    spigreen.setName("SpiralGreen");
    spigreen.setDirection(Direction::DOWN);
    MultiAnimation ma1(&canvas, &xmasColors);
    ma1.setName("RGSpirals");
    ma1.add(&spired);
    ma1.add(&spigreen);
    animator.addTimed(&ma1, 10000);

    Spiral spired1(&canvas, &xmasColors, 0, 0, 1, rColors, 10, 25);
    spired1.setName("SpRed1");
    spired1.setDirection(Direction::UP);

    Spiral spired2(&canvas, &xmasColors, 40, 0, 1, rColors, 10, 30);
    spired2.setName("SpRed2");
    spired2.setDirection(Direction::UP);
    spired2.setClearPrev(false);

    MultiAnimation ma2(&canvas, &xmasColors);
    ma2.setName("RedSpirals");
    ma2.add(&spired1);
    ma2.add(&spired2);
    animator.addTimed(&ma1, 10000);

    ArrayColorMap icicleMap(8);
    Icicles icicles(&canvas, &icicleMap, 10, 6, RGB(128, 128, 128));
    icicles.setName("Icicles");
    animator.addTimed(&icicles, 40000);

    ColorBars cb1(&canvas, &xmasColors, 20, 2);
    cb1.setName("CB1");
    animator.addTimed(&cb1, 10000);

    ColorBars cb2(&canvas, &xmasColors, 15, 3);
    cb2.setName("CB2");
    animator.addTimed(&cb2, 10000);

    FadingBars fb1(&canvas, &xmasColors, 20, 2);
    fb1.setName("FB1");
    animator.addTimed(&fb1, 10000);

    ArrayColorMap blucicleMap(8);
    Icicles blucicles(&canvas, &blucicleMap, 10, 6, RGB(0, 0, 128));
    blucicles.setName("Blucicles");
    animator.addTimed(&blucicles, 40000);
        
    FadingBars fb2(&canvas, &xmasColors, 10, 4);
    fb2.setName("FB2");
    animator.addTimed(&fb2, 10000);

    FadingBars fb3(&canvas, &xmasColors, 4, 2);
    fb3.setName("FB3");
    animator.addTimed(&fb3, 10000);

    FadingBars fb4(&canvas, &xmasColors, 4, 6);
    fb4.setName("FB4");
    animator.addTimed(&fb4, 10000);

    RotatingColumns rc1(&canvas, &xmasColors, 2, rgColors, 25);
    rc1.setName("RC1");
    animator.addTimed(&rc1, 10000);

    RotatingColumns rc2(&canvas, &xmasColors, 4, rgbwColors, 10);
    rc2.setName("RC2");
    animator.addTimed(&rc2, 10000);

    RotatingRows rr1(&canvas, &xmasColors, 2, rgColors, 4);
    rr1.setName("RR1");
    animator.addTimed(&rr1, 10000);

    RotatingRows rr2(&canvas, &xmasColors, 4, rgbwColors, 5);
    rr2.setName("RR2");
    animator.addTimed(&rr2, 10000);

    RotRandColumns rrc1(&canvas, &xmasColors, 2);
    rrc1.setName("RRC1");
    animator.addTimed(&rrc1, 10000);

    RotRandColumns rrc2(&canvas, &xmasColors, 4);
    rrc2.setName("RRC2");
    animator.addTimed(&rrc2, 10000);

    RotRandRows rrr1(&canvas, &xmasColors, 4);
    rrr1.setName("RRR1");
    animator.addTimed(&rrr1, 10000);

    RotRandRows rrr2(&canvas, &xmasColors, 2);
    rrr2.setName("RRR2");
    animator.addTimed(&rrr2, 10000);

    SimpleFont font(FontTwoPData);
    ScrollTexts sts(&canvas);
    ScrollText st1(&canvas, &font, "MERRY CHRISTMAS", 90, -30, xmasColors[0]);
    ScrollText st2(&canvas, &font, "HAPPY HOLIDAYS", 75, -45, xmasColors[1]);
    ScrollText st3(&canvas, &font, "JOYEUX NOEL", 55, 0, xmasColors[2]);
    ScrollText st4(&canvas, &font, "CHAG SAMEACH", 40, -10, xmasColors[3]);
    ScrollText st5(&canvas, &font, "FELIZ NAVIDAD", 25, -30, xmasColors[4]);
    ScrollText st6(&canvas, &font, "SEASON'S GREETINGS", 10, -20, xmasColors[5]);
    sts.add(&st1);
    sts.add(&st2);
    sts.add(&st3);
    sts.add(&st4);
    sts.add(&st5);
    sts.add(&st6);
    animator.addTimed(&sts, 20000);

    animator.init();

    while (true) {
        animator.step();
        if (animator.getFrameCount() % 200 == 0) {
            animator.printStats();
        }
    }
}
