//
// The indoor tree: a real 6-7 ft Christmas tree in the living room, wound
// with three strands of 400 seed pixels on the LED budget board (a Pico 2 W
// carrier), and the seed-pixel star from PicoLEDs' examples/IndoorTree/star
// on the output after them if there is one.
//
// It plays traditional Christmas lights, slowly, round and round from power
// on: warm white and old-fashioned multicolor (red, green, blue, orange,
// yellow) in the patterns an old light controller had (steady, twinkle,
// slo-glo, waves, a chase), plus the gold Starlight and some TwinkleFox.
// Every pattern fades in from the one before over a few seconds, and one
// time round is about half an hour. (It started as PicoLEDs' IndoorTree
// example, PicoLEDs#14/#24/#25.)
//
// It's a show firmware like the lawn props, so in a WiFi build (credentials
// in show/wifi_secrets.cmake, as for the others) it joins the WiFi on core 1
// and takes its commands over the network as well as USB serial:
//
//     http://indoortree.local/      (buttons, for a phone)
//     nc indoortree.local 4244
//     show/cmd.py next indoor
//
// and answers an Amazon Echo as a Philips Hue light called "Christmas tree"
// (-DALEXA_NAME="..." to change it), as WLED does: say "Alexa, discover
// devices" once, then "Alexa, turn off the Christmas tree", or "set the
// Christmas tree to 20 percent" (percent of full brightness, 255).
//
// and gets the show's self heal (a hung core 1 reboots the board) and log
// that survives a reboot (L). No OTA: the Pico 2 W hasn't the processor
// board's flash layout, and the tree is next to a laptop anyway.
//
// Wiring on the budget board (PICO_BOARD=led_budget_board, the budget-board
// preset): strands top to bottom on J2 outputs 1-3 (GP0-2), the star on
// output 4 (GP3). Strands that aren't plugged in don't matter. On a bare
// Pico 2 W it's five strands of 200 on GP2-6 and the star on GP7, as
// PicoLEDs' IndoorTree was.
//
// Commands (type one and press Enter; + and - work at once): ? lists them.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "Animator.h"
#include "BulbChase.h"
#include "HomeAssistant.h"
#include "Canvas.h"
#include "ClassicLights.h"
#include "HolidayPalettes.h"
#include "IndoorStar.h"
#include "ShowDirector.h"
#include "ShowLog.h"
#include "ShowRemote.h"
#include "ShowTime.h"
#include "Sprinkle.h"
#include "Starlight.h"
#include "Strip.h"
#include "TwinkleFox.h"
#include "pico/stdlib.h"

using namespace show;

//
// Any of these can be overridden from CMake (-DNUM_STRANDS=4 and so on).
#ifdef LED_BUDGET_BOARD
#ifndef NUM_STRANDS
#define NUM_STRANDS 3
#endif
#ifndef START_PIN
#define START_PIN 0
#endif
#ifndef STRAND_LEN
#define STRAND_LEN 400
#endif
#else
#ifndef NUM_STRANDS
#define NUM_STRANDS 5
#endif
#ifndef START_PIN
#define START_PIN 2
#endif
#ifndef STRAND_LEN
#define STRAND_LEN 200
#endif
#endif
//
// The star, on its own output after the strands; -DSTAR_PIN=-1 for none.
#ifndef STAR_PIN
#define STAR_PIN (START_PIN + NUM_STRANDS)
#endif
//
// Out of 255. Seed pixels are bright, and this is a living room: 40 is a
// cozy glow. + and - change it by BRIGHTNESS_STEP, B n sets it.
#ifndef BRIGHTNESS
#define BRIGHTNESS 40
#endif
#define BRIGHTNESS_STEP 8
//
// What Alexa calls the tree.
#ifndef ALEXA_NAME
#define ALEXA_NAME "Christmas tree"
#endif
//
// And Home Assistant (over MQTT).
#ifndef HA_NAME
#define HA_NAME "Indoor tree"
#endif
//
// Dithering keeps slow fades smooth at low brightness, but a channel worth
// less than a step or two (the green in a dim red bulb) blinks instead, so
// channels that scale below this many steps aren't (PicoLEDs#25, Steve: "a
// lot better"). D cycles through this, dithering everything, and none.
#ifndef DITHER_MIN
#define DITHER_MIN 4
#endif
//
// The three strands climb the tree one above the other, strand 1 on top,
// each starting (pixel 0, the end nearest the controller) at the bottom of
// its section and spiraling up (Steve 2026-12-21). So going up the tree is
// the last strand from pixel 0 to its end, then the one above it, and so on:
// one spiral of NUM_STRANDS x STRAND_LEN pixels, which the spiral chases run
// along. SPIRAL_FLIP has bit k set if strand k+1 runs the other way (pixel 0
// at the top of its section); F n tries it on the tree without a rebuild, and
// O shows each strand's ends to check.
#ifndef SPIRAL_FLIP
#define SPIRAL_FLIP 0
#endif
#define SPIRAL_LEN (NUM_STRANDS * STRAND_LEN)
//
// How long each pattern fades in from the one before.
#define FADE_MS 4000
#define FPS 40


static Canvas* canvas = nullptr;
static uint32_t spiralFlip = SPIRAL_FLIP;

/// @brief The canvas pixel at position i up the spiral, from the bottom.
static void spiralPixel(int i, int& x, int& y) {
    int section = i / STRAND_LEN;   // 0 is the bottom strand
    int j = i % STRAND_LEN;         // how far up that strand's section
    y = NUM_STRANDS - 1 - section;  // strand 1 (row 0) is on top
    x = (spiralFlip >> y) & 1 ? STRAND_LEN - 1 - j : j;
}

/// @brief One row of pixels in RAM, the whole spiral bottom to top, for an
/// animation to draw along before it's laid onto the strands.
class SpiralCanvas : public Canvas {
    std::vector<RGB> pixels;

   public:
    SpiralCanvas() : Canvas(SPIRAL_LEN), pixels(SPIRAL_LEN) {}
    uint getHeight() override { return 1; }
    bool set(int x, int y, const RGB& color) override {
        if (x < 0 || y != 0 || x >= SPIRAL_LEN) {
            return false;
        }
        pixels[x] = color;
        return true;
    }
    const RGB& get(uint x, uint y) override {
        static const RGB black(0, 0, 0);
        return y == 0 && x < (uint)SPIRAL_LEN ? pixels[x] : black;
    }
    void fill(const RGB& color) override {
        for (RGB& p : pixels) {
            p = color;
        }
    }
};


/// @brief Soft swells of light gliding along the spiral over a resting
/// glow: evenly spaced, each a slow rise and a long fade behind it, so they
/// read as lights rising up the tree (or, run backwards, drifting down).
/// Goes by the clock, a fraction of a pixel at a time, so it never ticks.
class SpiralGlow : public Animation {
    RGB base;
    RGB glow;
    float spacing;  // pixels from one swell to the next
    float head;     // pixels from dark to the brightest point
    float tail;     // pixels it fades over behind that
    float speed;    // pixels a second; negative goes down the tree

   public:
    SpiralGlow(Canvas* canvas, RGB base, RGB glow, float spacing, float head,
               float tail, float speed)
        : Animation(canvas, nullptr, 0),
          base(base),
          glow(glow),
          spacing(spacing),
          head(head),
          tail(tail),
          speed(speed) {}

    bool step() override {
        aw.start();
        float moved = speed * (float)(elapsedUs() / 1000) / 1000.0f;
        int w = canvas->getWidth();
        uint16_t prng16 = 4242;
        for (int i = 0; i < w; i++) {
            //
            // How far behind the nearest swell's peak this pixel is, along
            // the way it's going.
            float d = speed >= 0 ? moved - (float)i : (float)i - (w - 1 + moved);
            d = fmodf(d, spacing);
            if (d < 0) {
                d += spacing;
            }
            float level = 0;
            if (d < tail) {
                float f = 1.0f - d / tail;
                level = f * f;  // a long, soft fade behind the peak
            } else if (d > spacing - head) {
                float f = (d - (spacing - head)) / head;
                level = f * f * (3 - 2 * f);  // a smooth rise ahead of it
            }
            prng16 = (uint16_t)(prng16 * 2053) + 1384;
            uint8_t own = 200 + ((prng16 >> 8) % 56);
            RGB c = base.lerp8(glow, (uint8_t)(level * 255));
            canvas->set(i, 0, ClassicLights::dimBulb(c, own));
        }
        aw.finish();
        return true;
    }
};

/// @brief Runs an animation along the spiral, then lays it on the tree.
class OnSpiral : public Animation {
    SpiralCanvas* spiral;
    Animation* inner;

   public:
    OnSpiral(Canvas* canvas, SpiralCanvas* spiral, Animation* inner)
        : Animation(canvas, nullptr, 0), spiral(spiral), inner(inner) {}

    int getFPS() override { return inner->getFPS(); }
    void startClock(uint64_t now) override {
        Animation::startClock(now);
        inner->startClock(now);
    }
    void setFrameTime(uint64_t now) override {
        Animation::setFrameTime(now);
        inner->setFrameTime(now);
    }
    void init() override { inner->init(); }
    void finish() override { inner->finish(); }
    bool step() override {
        bool more = inner->step();
        for (int i = 0; i < SPIRAL_LEN; i++) {
            int x, y;
            spiralPixel(i, x, y);
            canvas->set(x, y, spiral->get(i, 0));
        }
        return more;
    }
};

//
// O: each strand's ends, to check which way it runs: green at pixel 0 (the
// controller end), red at the far end, both 20 pixels, the rest dark. With
// the strands right, every section is green at the bottom and red at the top.
static bool checking = false;
//
// X / W (and Alexa): the lights off or on, until a reboot.
static bool lightsOn = true;
//
// Home Assistant's solid color (see serveHomeAssistant), and its effects.
static bool solid = false;
static RGB solidColor = RGB(255, 150, 60);
static const char* haEffects[24 + 2];
static int haEffectCount = 0;
static void setSolid(bool on);

static void drawCheck() {
    canvas->clear();
    for (int y = 0; y < NUM_STRANDS; y++) {
        for (int k = 0; k < 20; k++) {
            canvas->set(k, y, RGB(0, 170, 25));
            canvas->set(STRAND_LEN - 1 - k, y, RGB(255, 18, 0));
        }
    }
}

/// @brief One pattern in the loop.
struct Pattern {
    Animation* animation;  // a CrossFade round the pattern
    const char* name;
    uint32_t seconds;
};

/// @brief Plays the patterns in turn for their times, or holds one (G n).
class IndoorAnimator : public Animator {
    std::vector<Pattern> patterns;
    uint64_t patternStartUs = 0;
    bool held = false;

   public:
    IndoorAnimator(Canvas* canvas) : Animator(canvas, FPS) {}

    void addPattern(Animation* a, const char* name, uint32_t seconds) {
        patterns.push_back({a, name, seconds});
        add(a);
    }

    int count() { return (int)patterns.size(); }
    int current() { return pos; }
    bool isHeld() { return held; }
    const char* name(int i) { return patterns[i].name; }

    void init() override {
        Animator::init();
        patternStartUs = time_us_64();
    }

    void animationChanged() override {
        printf("Now showing %d: %s\n", pos + 1, patterns[pos].name);
    }

    bool step() override {
        if (!held && !patterns.empty() &&
            time_us_64() - patternStartUs >=
                (uint64_t)patterns[pos].seconds * 1000000) {
            go(pos + 1);
        }
        return Animator::step();
    }

    /// @brief Starts pattern i (wrapping round), fading in from what's
    /// showing now.
    void go(int i) {
        int n = count();
        if (n == 0) {
            return;
        }
        animations[pos]->finish();
        pos = (i % n + n) % n;
        animationChanged();
        uint64_t now = clockUs();
        startAnimation(animations[pos], now - now % usPerFrame + usPerFrame);
        patternStartUs = time_us_64();
    }

    void skip(int by) { go(pos + by); }

    void hold(int i) {
        held = true;
        go(i);
    }

    void carryOn() {
        held = false;
        patternStartUs = time_us_64();
    }

    uint64_t usIntoPattern() { return time_us_64() - patternStartUs; }
    uint32_t patternSeconds() { return patterns[pos].seconds; }

    void list() {
        for (int i = 0; i < count(); i++) {
            printf("%c %2d: %-16s %2lu min\n", i == pos ? '>' : ' ', i + 1,
                   patterns[i].name, (unsigned long)(patterns[i].seconds / 60));
        }
    }
};

static IndoorAnimator* show_ = nullptr;
static std::vector<Animation*> keep;
//
// Fairy lights' purple and blue glints, for V and U.
static Sprinkle* purple = nullptr;
static Sprinkle* blue = nullptr;
// The most V allows: a glint lasts about 2.4 s and Sprinkle has room for
// kMaxGlints at once.
static constexpr int kMaxPurple = 12;

/// @brief Adds a pattern to the loop, fading in from what came before.
static void add(Animation* a, const char* name, uint32_t minutes) {
    a->setName(name);
    CrossFade* f = new CrossFade(a, FADE_MS);
    keep.push_back(a);
    keep.push_back(f);
    show_->addPattern(f, name, minutes * 60);
}

static void setBrightness(int b) {
    b = b < 1 ? 1 : (b > 255 ? 255 : b);
    canvas->setBrightness((uint8_t)b);
    printf("Brightness %d of 255 (until a reboot)\n", b);
}

static void printDithering() {
    Renderer* r = canvas->getRenderer();
    if (!r->getDithering()) {
        printf("Dithering off\n");
    } else if (r->getDitherMin() > 0) {
        printf("Dithering on, except channels under %d\n", r->getDitherMin());
    } else {
        printf("Dithering on, every channel\n");
    }
}

/// @brief Steps through: dithering with the minimum, everything, off.
static void cycleDithering() {
    Renderer* r = canvas->getRenderer();
    if (!r->getDithering()) {
        r->setDithering(true);
        r->setDitherMin(DITHER_MIN);
    } else if (r->getDitherMin() > 0) {
        r->setDitherMin(0);
    } else {
        r->setDithering(false);
    }
    printDithering();
}

static void printStatus() {
    uint64_t in = show_->usIntoPattern() / 1000000;
    uint64_t up = time_us_64() / 1000000;
    printf("Indoor tree: %d %s %llu:%02llu", show_->current() + 1,
           show_->name(show_->current()), (unsigned long long)(in / 60),
           (unsigned long long)(in % 60));
    if (show_->isHeld()) {
        printf(" [HELD: N to go on]");
    } else {
        printf("/%lu:00", (unsigned long)(show_->patternSeconds() / 60));
    }
    printf(" (%d of %d) | brightness %d | up %llu:%02llu:%02llu\n",
           show_->current() + 1, show_->count(), canvas->getBrightness(),
           (unsigned long long)(up / 3600), (unsigned long long)(up / 60 % 60),
           (unsigned long long)(up % 60));
    TimeStatus ts = TimeService::status();
    const char* host = TimeService::hostName();
    printf("      WiFi: %s%s%s%s\n",
           !ts.radioOk ? "no radio"
           : ts.wifiUp ? "up"
                       : "down",
           host[0] ? " (" : "", host, host[0] ? ".local)" : "");
    printDithering();
    printf("      Lights %s (X / W, or Alexa: \"%s\")%s\n",
           lightsOn ? "ON" : "OFF", ALEXA_NAME,
           solid ? " in Home Assistant's SOLID COLOR (N ends it)" : "");
    HomeAssistant::printStatus();
    printf("      Build: %s\n", ShowDirector::buildVersion());
    TimeService::printHealth();
}

static void printHelp() {
    printf(
        "Indoor tree commands (type one and press Enter; + and - work at "
        "once), build %s:\n"
        "  S      status: the pattern, brightness, WiFi, build\n"
        "  J      skip to the next pattern\n"
        "  K      back to the previous pattern\n"
        "  G n    go to pattern n and stay on it\n"
        "  N      carry on round the loop\n"
        "  P      list the patterns\n"
        "  + / -  brightness up / down by %d\n"
        "  B n    brightness n (1-255; boots at %d)\n"
        "  D      dithering: low channels not dithered (boot) / all / off\n"
        "  X / W  lights off / on (until a reboot; Alexa does these too)\n"
        "  V n    purple glints a second in Fairy lights (0-12, boots at 4)\n"
        "  U n    blue glints a second in Fairy lights (0-12, boots at 4)\n"
        "  O      check the strands: green at each one's controller end, red\n"
        "         at the far end (should be green at the bottom); O again ends\n"
        "  F n    flip strand n's direction up the spiral (until a reboot)\n"
        "  L      the log (survives a reboot)\n"
        "  ?      this list\n",
        ShowDirector::buildVersion(), BRIGHTNESS_STEP, BRIGHTNESS);
}

/// @brief Runs one command line, from the serial port or the network.
static void command(const char* line) {
    while (*line == ' ') {
        line++;
    }
    char c = *line;
    if (c == 0) {
        return;
    }
    const char* arg = line + 1;
    while (*arg == ' ') {
        arg++;
    }
    bool hasArg = *arg >= '0' && *arg <= '9';
    int n = hasArg ? atoi(arg) : 0;
    switch (c) {
        case 'S':
        case 's':
            printStatus();
            break;
        case 'J':
        case 'j':
            show_->skip(1);
            break;
        case 'K':
        case 'k':
            show_->skip(-1);
            break;
        case 'G':
        case 'g':
            if (!hasArg || n < 1 || n > show_->count()) {
                printf("G wants a pattern number, 1-%d (P lists them)\n",
                       show_->count());
            } else {
                show_->hold(n - 1);
                printf("Held on %d: N to go on round the loop\n", n);
            }
            break;
        case 'N':
        case 'n':
            setSolid(false);
            show_->carryOn();
            printf("Going on round the loop\n");
            break;
        case 'P':
        case 'p':
            show_->list();
            break;
        case '+':
        case '=':
            setBrightness(canvas->getBrightness() + BRIGHTNESS_STEP);
            break;
        case '-':
        case '_':
            setBrightness(canvas->getBrightness() - BRIGHTNESS_STEP);
            break;
        case 'B':
        case 'b':
            if (hasArg) {
                setBrightness(n);
            } else {
                printf("Brightness %d of 255\n", canvas->getBrightness());
            }
            break;
        case 'O':
        case 'o':
            checking = !checking;
            printf(checking ? "Checking: green = pixel 0 end, red = far end. "
                              "O to go back to the show\n"
                            : "Back to the show\n");
            break;
        case 'F':
        case 'f':
            if (!hasArg || n < 1 || n > NUM_STRANDS) {
                printf("F wants a strand number, 1-%d\n", NUM_STRANDS);
            } else {
                spiralFlip ^= 1u << (n - 1);
                printf("Strand %d now has pixel 0 at the %s of its section "
                       "(until a reboot; build with -DSPIRAL_FLIP=%lu to "
                       "keep it)\n",
                       n, (spiralFlip >> (n - 1)) & 1 ? "top" : "bottom",
                       (unsigned long)spiralFlip);
            }
            break;
        case 'V':
        case 'v':
            if (hasArg) {
                purple->setGlintsPerSecond(n > kMaxPurple ? kMaxPurple : n);
            }
            printf("Purple: %u glints a second in Fairy lights (V n, 0-%d; "
                   "until a reboot)\n",
                   purple->getGlintsPerSecond(), kMaxPurple);
            break;
        case 'U':
        case 'u':
            if (hasArg) {
                blue->setGlintsPerSecond(n > kMaxPurple ? kMaxPurple : n);
            }
            printf("Blue: %u glints a second in Fairy lights (U n, 0-%d; "
                   "until a reboot)\n",
                   blue->getGlintsPerSecond(), kMaxPurple);
            break;
        case 'D':
        case 'd':
            cycleDithering();
            break;
        case 'X':
        case 'x':
            lightsOn = false;
            printf("Lights off (W turns them back on)\n");
            break;
        case 'W':
        case 'w':
            if (!lightsOn) {
                lightsOn = true;
                //
                // Fade back in from black where the loop left off.
                show_->go(show_->current());
            }
            printf("Lights on\n");
            break;
        case 'L':
        case 'l':
            ShowLog::dump();
            break;
        case '?':
        case 'H':
        case 'h':
            printHelp();
            break;
        default:
            printf("Don't know '%s'; ? lists the commands\n", line);
            break;
    }
}

//
// Home Assistant (builds with an MQTT broker, show/include/HomeAssistant.h):
// the tree is a light called HA_NAME there, with on/off (X / W), brightness
// (B), a color (the whole tree in that one color, until another effect or
// N) and effects: Loop (N), each pattern (G n) and Solid color.

/// @brief Sets the effect list up, once the patterns are made.
static void serveHomeAssistant(int patterns) {
    int n = 0;
    haEffects[n++] = "Loop";
    for (int i = 0; i < patterns && i < 24; i++) {
        haEffects[n++] = show_->name(i);
    }
    haEffects[n++] = "Solid color";
    haEffectCount = n;
    HomeAssistant::setLight(HA_NAME, haEffects, haEffectCount);
}

static void setSolid(bool on) {
    if (solid && !on && lightsOn) {
        show_->go(show_->current());  // Fade the pattern back in.
    }
    solid = on;
}

/// @brief Takes Home Assistant's asks and tells it how things are, once a
/// frame.
static void homeAssistantPoll(int patterns) {
    LightAsk ask;
    if (HomeAssistant::take(ask)) {
        if (ask.effect == 0) {
            setSolid(false);
            command("N");
        } else if (ask.effect > 0 && ask.effect <= patterns) {
            setSolid(false);
            char g[16];
            snprintf(g, sizeof g, "G %d", (int)ask.effect);
            command(g);
        } else if (ask.effect == haEffectCount - 1) {
            setSolid(true);
            printf("Home Assistant: solid color\n");
        }
        if (ask.hasColor) {
            solidColor = RGB(ask.r, ask.g, ask.b);
            setSolid(true);
            printf("Home Assistant: solid color %u,%u,%u\n", ask.r, ask.g,
                   ask.b);
        }
        if (ask.brightness > 0) {
            setBrightness(ask.brightness);
        }
        if (ask.on == 0 && lightsOn) {
            command("X");
        } else if (ask.on == 1 && !lightsOn) {
            command("W");
        }
    }
    LightState st;
    st.on = lightsOn;
    st.brightness = canvas->getBrightness();
    st.r = solidColor.r;
    st.g = solidColor.g;
    st.b = solidColor.b;
    st.effect = solid                 ? (int16_t)(haEffectCount - 1)
                : !show_->isHeld()    ? 0
                : show_->current() < patterns ? (int16_t)(show_->current() + 1)
                                              : -1;
    HomeAssistant::state(st);
}

//
// The phone page (http://indoortree.local/): a button per pattern, built
// from the list once it's made, plus next/back, brightness and status. Each
// button sends a command (GET /cmd?c=J) and shows what it printed.
static char webPage[6144];

static void buildWebPage() {
    int n = snprintf(webPage, sizeof webPage, "%s",
        "<!DOCTYPE html><html><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        SHOW_FAVICON_TREE
        "<title>Indoor tree</title><style>"
        "body{font-family:-apple-system,system-ui,sans-serif;margin:16px;"
        "background:#1b120c;color:#f6e7cf}"
        "h1{font-size:1.3em;margin:0 0 12px;color:#ffcf7a}"
        ".row{display:flex;gap:8px;margin-bottom:8px}"
        "button{flex:1;font-size:1.05em;padding:14px 6px;border:0;"
        "border-radius:10px;background:#3a2617;color:#f6e7cf}"
        "button:active{background:#6b4423}"
        ".p button{display:block;width:100%;margin-bottom:6px;text-align:left;"
        "padding:12px 14px}"
        "pre{white-space:pre-wrap;font-size:.85em;background:#120c08;"
        "padding:10px;border-radius:8px;min-height:3em}"
        "</style></head><body><h1>&#127876; Indoor tree</h1>"
        "<div class=row><button onclick=\"c('K')\">&#9664; Back</button>"
        "<button onclick=\"c('J')\">Next &#9654;</button></div>"
        "<div class=row><button onclick=\"c('-')\">Dimmer</button>"
        "<button onclick=\"c('+')\">Brighter</button></div>"
        "<div class=row><button onclick=\"c('X')\">Lights off</button>"
        "<button onclick=\"c('W')\">Lights on</button></div>"
        "<div class=row><button onclick=\"c('N')\">Go round the loop</button>"
        "<button onclick=\"c('S')\">Status</button></div>"
        "<pre id=o></pre><div class=p>");
    for (int i = 0; i < show_->count() && n < (int)sizeof webPage - 200; i++) {
        n += snprintf(webPage + n, sizeof webPage - n,
                      "<button onclick=\"c('G %d')\">%d. %s</button>", i + 1,
                      i + 1, show_->name(i));
    }
    snprintf(webPage + n, sizeof webPage - n, "%s",
        "</div><script>"
        "function c(x){fetch('/cmd?c='+encodeURIComponent(x))"
        ".then(r=>r.text()).then(t=>{if(x!='S')return fetch('/cmd?c=S')"
        ".then(r=>r.text()).then(s=>t+s);return t})"
        ".then(t=>{document.getElementById('o').textContent=t})"
        ".catch(e=>{document.getElementById('o').textContent='No answer: '+e})}"
        "c('S')</script></body></html>");
}

static char line[48];
static int lineLen = 0;

/// @brief Commands from the network (at most one a frame) and the serial
/// port, without blocking.
static void poll() {
    char cmd[sizeof line];
    if (RemoteCommands::take(cmd, sizeof cmd)) {
        command(cmd);
        RemoteCommands::done();
    }
    AlexaAsk ask;
    if (RemoteCommands::alexaTake(ask)) {
        if (ask.brightness > 0) {
            setBrightness(ask.brightness);
        }
        if (ask.on >= 0) {
            command(ask.on ? "W" : "X");
        }
    }
    RemoteCommands::alexaState(lightsOn, canvas->getBrightness());
    homeAssistantPoll(show_->count());
    while (true) {
        int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT || c < 0) {
            return;
        }
        if (lineLen == 0 && (c == '+' || c == '=' || c == '-' || c == '_')) {
            char one[2] = {(char)c, 0};
            command(one);
            continue;
        }
        if (c == '\r' || c == '\n') {
            line[lineLen] = 0;
            command(line);
            lineLen = 0;
        } else if ((c == '\b' || c == 127) && lineLen > 0) {
            lineLen--;
        } else if (lineLen < (int)sizeof(line) - 1 && c >= ' ' && c < 127) {
            line[lineLen++] = (char)c;
        }
    }
}

int main() {
    stdio_init_all();
    sleep_ms(2000);
    printf("ShowIndoorTree: %d strands on GP%d-GP%d, %d pixels each\n",
           NUM_STRANDS, START_PIN, START_PIN + NUM_STRANDS - 1, STRAND_LEN);

    //
    // Core 1 first, as in every show firmware: it sets the radio up and
    // claims its PIO state machine before the LEDs claim theirs.
    TimeService::start();

    canvas = new Canvas(STRAND_LEN);
    for (int i = 0; i < NUM_STRANDS; i++) {
        Strip* s = new Strip(START_PIN + i, STRAND_LEN);
        s->setColorOrder(ColorOrder::ORGB);
        canvas->add(s);
    }
    //
    // The star goes straight to the renderer rather than onto the canvas, so
    // the tree's patterns don't draw on it; it draws itself.
    IndoorStar* star = nullptr;
    Strip* starStrip = nullptr;
    if (STAR_PIN >= 0) {
        starStrip = new Strip(STAR_PIN, IndoorStar::length());
        starStrip->setColorOrder(ColorOrder::ORGB);
        canvas->getRenderer()->add(starStrip);
        star = new IndoorStar(starStrip);
    }
    canvas->setBrightness(BRIGHTNESS);
    canvas->setDithering(true);
    canvas->getRenderer()->setDitherMin(DITHER_MIN);
    canvas->setup();
    canvas->clear();
    canvas->show();

    IndoorAnimator animator(canvas);
    show_ = &animator;

    std::vector<RGB> warm = {ClassicLights::WarmWhite};
    const std::vector<RGB>& multi = ClassicLights::Multicolor;
    std::vector<RGB> redGreen = {RGB(255, 18, 0), RGB(0, 170, 25)};

    add(new ClassicLights(canvas, warm), "Warm white", 5);
    add(new ClassicLights(canvas, warm, ClassicMode::TWINKLE), "Warm twinkle",
        3);
    add(new ClassicLights(canvas, multi), "Multicolor", 5);
    add(new ClassicLights(canvas, multi, ClassicMode::TWINKLE),
        "Multi twinkle", 3);
    add(new ClassicLights(canvas, multi, ClassicMode::SLO_GLO), "Slo-glo", 2);
    add(new Starlight(canvas, RGB(213, 150, 20), RGB(255, 240, 200), 15),
        "Starlight", 3);
    add(new ClassicLights(canvas, multi, ClassicMode::IN_WAVES), "In waves",
        2);
    //
    // Old C9s twinkling, slow, with the string resting at a dim warm glow
    // rather than going dark.
    TwinkleFox* c9 = new TwinkleFox(canvas, 2, 6, 600);
    c9->addPalette(RetroC9Palette);
    c9->setBackground(RGB(12, 5, 1));
    add(c9, "C9 twinkle", 3);
    //
    // Quicker and deeper than SLOW_CHASE's default, which on a tree reads as
    // fading rather than moving: the lit bulbs step along every half second.
    ClassicLights* chase =
        new ClassicLights(canvas, redGreen, ClassicMode::SLOW_CHASE);
    chase->setPeriodMs(2000);
    chase->setFloor(8);
    add(chase, "Red-green chase", 2);

    //
    // Christmas bands climbing the tree along the spiral, then coming back
    // down: red, green and warm white, 40 pixels each, gliding a pixel every
    // 150 ms, each pixel glowing from one color to the next over the whole
    // step (the house string's Christmas wipe 2, scaled for 1,200 seed
    // pixels). A band takes three minutes to climb the tree, and a new
    // color sets out every 6 s.
    const RGB warmWhite = ClassicLights::WarmWhite;
    std::vector<RGB> bands;
    for (const RGB& c : {redGreen[0], redGreen[1], warmWhite}) {
        bands.insert(bands.end(), 40, c);
    }
    SpiralCanvas* spiral = new SpiralCanvas();
    BulbChase* climb = new BulbChase(spiral, bands, ChaseMode::CRAWL, 150);
    climb->setSoftness(255);
    add(new OnSpiral(canvas, spiral, climb), "Spiral up", 3);

    //
    // Gold swells rising up the tree over a low ember glow: four on the
    // tree at once, each a minute and a half from bottom to top.
    add(new OnSpiral(canvas, spiral,
                     new SpiralGlow(spiral, RGB(40, 14, 2), RGB(255, 150, 20),
                                    300, 90, 150, 13)),
        "Gold rising", 3);

    //
    // Fairy lights, with a few purple glints among them (Steve 2026-12-21;
    // the show's Sprinkle, as in the trees' Hearth): 4 a second over the
    // whole tree.
    TwinkleFox* fairy = new TwinkleFox(canvas, 2, 7, 600);
    fairy->addPalette(FairyLightPalette);
    purple = new Sprinkle(canvas, fairy, RGB(150, 0, 255), 4);
    keep.push_back(purple);
    //
    // And blue ones among them too (Steve's son asked, 2026-12-21).
    blue = new Sprinkle(canvas, purple, RGB(0, 60, 255), 4);
    add(blue, "Fairy lights", 3);
    keep.push_back(fairy);

    //
    // A candy cane wound round the tree: red and white stripes of 8
    // pixels, turning slowly upward, each pixel a long glow into the next.
    std::vector<RGB> cane(8, RGB(255, 18, 0));
    cane.insert(cane.end(), 8, RGB(255, 190, 120));
    BulbChase* caneChase = new BulbChase(spiral, cane, ChaseMode::CRAWL, 500);
    caneChase->setSoftness(255);
    add(new OnSpiral(canvas, spiral, caneChase), "Candy cane", 3);

    //
    // The tree filling from the bottom with one color after another, several
    // on their way up at once (Steve: one at a time was a long wait): bands
    // of 200 pixels of red, green, warm white and gold climbing 33 pixels a
    // second, so a new color sets out every 6 s and each takes 36 s to the
    // top, six bands on the tree at a time.
    std::vector<RGB> fillBands;
    for (const RGB& c : {RGB(255, 18, 0), RGB(0, 170, 25), warmWhite,
                         RGB(255, 130, 10)}) {
        fillBands.insert(fillBands.end(), 200, c);
    }
    BulbChase* fill = new BulbChase(spiral, fillBands, ChaseMode::CRAWL, 30);
    fill->setSoftness(255);
    add(new OnSpiral(canvas, spiral, fill), "Christmas fill", 3);

    //
    // Snow drifting down the tree: soft white flakes with long tails over
    // a deep blue night, three at a time, two minutes top to bottom.
    add(new OnSpiral(canvas, spiral,
                     new SpiralGlow(spiral, RGB(0, 6, 30), RGB(200, 220, 255),
                                    400, 30, 160, -10)),
        "Drifting snow", 3);

    BulbChase* descend = new BulbChase(spiral, bands, ChaseMode::CRAWL, 150);
    descend->setSoftness(255);
    descend->setReverse(true);
    add(new OnSpiral(canvas, spiral, descend), "Spiral down", 3);

    buildWebPage();
    RemoteCommands::setWebPage(webPage);
    RemoteCommands::setAlexa(ALEXA_NAME);
    serveHomeAssistant(show_->count());

    if (star != nullptr) {
        printf("Star on GP%d: %d pixels on the strand, %d showing\n", STAR_PIN,
               IndoorStar::length(), (int)star->getPixels().size());
    }
    printHelp();

    animator.init();
    while (true) {
        //
        // Draw the star first, so it goes out with the tree's next frame.
        if (star != nullptr) {
            if (lightsOn && solid) {
                starStrip->fill(solidColor);
            } else if (lightsOn) {
                star->draw(time_us_64());
            } else {
                starStrip->fill(RGB::Black);
            }
        }
        if (!lightsOn) {
            canvas->clear();
            canvas->show();
            sleep_ms(1000 / FPS);
        } else if (checking) {
            drawCheck();
            canvas->show();
            sleep_ms(1000 / FPS);
        } else if (solid) {
            canvas->fill(solidColor);
            canvas->show();
            sleep_ms(1000 / FPS);
        } else {
            animator.step();
        }
        //
        // The self heal and core 1's log, as ShowDirector::update does it.
        TimeService::noteFrame();
        poll();
        if (animator.getFrameCount() % 24000 == 0) {
            animator.printStats();
        }
    }
}
