//
// The house string: one string of 100 bulb pixels in the house (it was on a
// WLED controller), on the LED budget board, playing the classic Christmas
// light patterns: steady old-fashioned multicolor, twinkles, slo-glo, the
// gold Starlight, and proper chases in Christmas colors (red-green, candy
// cane, a marquee, color wipes) that step a bulb at a time like an old
// flasher (show/BulbChase). Each pattern fades in from the one before, and
// once round is about half an hour.
//
// It's built like the indoor tree (ShowIndoorTree), so in a WiFi build
// (credentials in show/wifi_secrets.cmake, as for the others) it takes its
// commands over the network as well as USB serial:
//
//     http://housestring.local/     (buttons, for a phone)
//     nc housestring.local 4244
//     show/cmd.py next house
//
// and gets the show's self heal and the log that survives a reboot (L).
//
// Wiring on the budget board (the budget-board preset): the string on J2
// output 1 (GP0). On a bare Pico 2 W, GP2. -DDATA_PIN=n for another.
//
// Bulb strings come in different color orders. O shows red, green, blue,
// dark, dark from the controller end and says which order it's using;
// O again tries the next. Build the right one in with -DCOLOR_ORDER=...
//
// Commands (type one and press Enter; + and - work at once): ? lists them.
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
#include "ShowDirector.h"
#include "ShowLog.h"
#include "ShowRemote.h"
#include "ShowSchedule.h"
#include "ShowTime.h"
#include "Starlight.h"
#include "Strip.h"
#include "TwinkleFox.h"
#include "pico/stdlib.h"

using namespace show;

//
// Any of these can be overridden from CMake (-DNUM_BULBS=50 and so on).
#ifndef NUM_BULBS
#define NUM_BULBS 100
#endif
#ifndef DATA_PIN
#ifdef LED_BUDGET_BOARD
#define DATA_PIN 0
#else
#define DATA_PIN 2
#endif
#endif
//
// Most WS2811 bullet strings are RGB; strips are often GRB. O finds out.
#ifndef COLOR_ORDER
#define COLOR_ORDER ORGB
#endif
//
// Out of 255. Bulb pixels are bright and this is indoors. + and - change it
// by BRIGHTNESS_STEP, B n sets it.
#ifndef BRIGHTNESS
#define BRIGHTNESS 64
#endif
#define BRIGHTNESS_STEP 8
//
// What Alexa calls the string (it answers an Echo as a Philips Hue light, as
// WLED did): "Alexa, turn off the Christmas string" is X, on is W.
#ifndef ALEXA_NAME
#define ALEXA_NAME "Christmas string"
#endif
//
// And Home Assistant (over MQTT).
#ifndef HA_NAME
#define HA_NAME "House string"
#endif
//
// As on the indoor tree (PicoLEDs#25): channels that scale below this many
// steps aren't dithered, so dim colors don't blink. D cycles it.
#ifndef DITHER_MIN
#define DITHER_MIN 4
#endif
//
// How long each pattern fades in from the one before.
#define FADE_MS 3000
#define FPS 40

/// @brief One pattern: in the loop for its time, or (seconds 0) only when
/// asked for, like the color check.
struct Pattern {
    Animation* animation;  // a CrossFade round the pattern
    const char* name;
    uint32_t seconds;
};

/// @brief Plays the loop's patterns in turn for their times, or holds one
/// (G n, or O for the color check).
class HouseAnimator : public Animator {
    std::vector<Pattern> patterns;
    /// @brief The patterns before this go round the loop; the rest only
    /// play when held.
    int loopCount = 0;
    uint64_t patternStartUs = 0;
    bool held = false;

    /// @brief Starts pattern i, fading in from what's showing now.
    void start(int i) {
        animations[pos]->finish();
        pos = i;
        animationChanged();
        uint64_t now = clockUs();
        startAnimation(animations[pos], now - now % usPerFrame + usPerFrame);
        patternStartUs = time_us_64();
    }

   public:
    HouseAnimator(Canvas* canvas) : Animator(canvas, FPS) {}

    /// @brief Adds a pattern; seconds 0 keeps it out of the loop. Add the
    /// loop's patterns first.
    void addPattern(Animation* a, const char* name, uint32_t seconds) {
        patterns.push_back({a, name, seconds});
        add(a);
        if (seconds > 0) {
            loopCount = (int)patterns.size();
        }
    }

    int count() { return (int)patterns.size(); }
    int inLoop() { return loopCount; }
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
        if (!held && loopCount > 0 &&
            time_us_64() - patternStartUs >=
                (uint64_t)patterns[pos].seconds * 1000000) {
            go(pos + 1);
        }
        return Animator::step();
    }

    /// @brief Starts loop pattern i, wrapping round the loop.
    void go(int i) {
        if (loopCount == 0) {
            return;
        }
        if (pos >= loopCount) {
            i = 0;  // leaving the color check: back to the top
        }
        start((i % loopCount + loopCount) % loopCount);
    }

    void skip(int by) { go(pos + by); }

    /// @brief Shows pattern i (any of them) and stays on it.
    void hold(int i) {
        held = true;
        if (i != pos) {
            start(i);
        }
    }

    void carryOn() {
        held = false;
        if (pos >= loopCount) {
            go(0);
        }
        patternStartUs = time_us_64();
    }

    uint64_t usIntoPattern() { return time_us_64() - patternStartUs; }
    uint32_t patternSeconds() { return patterns[pos].seconds; }

    void list() {
        for (int i = 0; i < count(); i++) {
            printf("%c %2d: %-18s", i == pos ? '>' : ' ', i + 1,
                   patterns[i].name);
            if (patterns[i].seconds > 0) {
                printf(" %2lu min\n", (unsigned long)(patterns[i].seconds / 60));
            } else {
                printf(" (only when picked)\n");
            }
        }
    }
};

static Canvas* canvas = nullptr;
static HouseAnimator* show_ = nullptr;
static std::vector<Animation*> keep;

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

//
// The string's color order, which O steps through.
static Strip* strip = nullptr;
static int checkPattern = -1;

struct OrderName {
    ColorOrder order;
    const char* name;
    const char* define;
};
static const OrderName kOrders[] = {
    {ORGB, "RGB", "ORGB"}, {OGRB, "GRB", "OGRB"}, {OBRG, "BRG", "OBRG"},
    {ORBG, "RBG", "ORBG"}, {OGBR, "GBR", "OGBR"}, {OBGR, "BGR", "OBGR"},
};
static const int kNumOrders = sizeof kOrders / sizeof kOrders[0];

static int orderIndex() {
    for (int i = 0; i < kNumOrders; i++) {
        if (kOrders[i].order == strip->getColorOrder()) {
            return i;
        }
    }
    return 0;
}

static void printOrder() {
    const OrderName& o = kOrders[orderIndex()];
    printf("Color order %s (build it in with -DCOLOR_ORDER=%s)\n", o.name,
           o.define);
}

/// @brief Shows the color check; if it's already showing, tries the next
/// color order.
static void colorCheck() {
    if (show_->current() == checkPattern && show_->isHeld()) {
        strip->setColorOrder(kOrders[(orderIndex() + 1) % kNumOrders].order);
    } else {
        show_->hold(checkPattern);
    }
    printOrder();
    printf("From the controller end the bulbs should go red, green, blue, "
           "dark, dark. O again tries the next order; N goes back to the "
           "loop.\n");
}

//
// Lights on 4:30 pm to 11 pm local time (Steve, 2026-12-20), going by NTP.
// Until the WiFi has told us the time it stays on. X turns it off and W on
// by hand; either lasts until the schedule next changes (off at 9 pm stays
// off through 11 pm and comes on at 4:30 pm tomorrow).
#ifndef ON_MINUTE
#define ON_MINUTE (16 * 60 + 30)
#endif
#ifndef OFF_MINUTE
#define OFF_MINUTE (23 * 60)
#endif
static const ShowHours kHours = {-5 * 60, ON_MINUTE, OFF_MINUTE};

enum class Override { NONE, ON, OFF };
static Override override_ = Override::NONE;
static bool lastScheduled = true;
static bool lightsOn = true;
//
// Home Assistant's solid color (see serveHomeAssistant), and its effects.
static bool solid = false;
static RGB solidColor = RGB(255, 150, 60);
static const char* haEffects[24 + 2];
static int haEffectCount = 0;
static void setSolid(bool on);

/// @brief Whether the schedule says on now, and whether we know the time.
static bool scheduledOn(bool& known) {
    TimeStatus ts = TimeService::status();
    known = ts.source != TimeSource::NONE;
    if (!known) {
        return true;
    }
    int64_t unixUs = (int64_t)time_us_64() + ts.offsetUs;
    int y, mo, d, h, mi, sec;
    localTime(unixUs, kHours.utcOffsetMinutes, y, mo, d, h, mi, sec);
    int m = h * 60 + mi;
    if (kHours.startMinute <= kHours.endMinute) {
        return m >= kHours.startMinute && m < kHours.endMinute;
    }
    return m >= kHours.startMinute || m < kHours.endMinute;
}

/// @brief Whether the lights should be on now, after any override.
static bool wantOn() {
    bool known;
    bool sched = scheduledOn(known);
    if (sched != lastScheduled) {
        override_ = Override::NONE;  // the schedule moved on; so do we
        lastScheduled = sched;
    }
    if (override_ != Override::NONE) {
        return override_ == Override::ON;
    }
    return sched;
}

static void printPower() {
    bool known;
    bool sched = scheduledOn(known);
    printf("      Lights %s (%s); schedule %d:%02d pm to %d:%02d pm, %s\n",
           lightsOn ? "ON" : "OFF",
           override_ == Override::ON    ? "W: on until the schedule changes"
           : override_ == Override::OFF ? "X: off until the schedule changes"
           : !known                     ? "no time yet, so on"
                                        : "by the schedule",
           (int)(kHours.startMinute / 60 - 12), (int)(kHours.startMinute % 60),
           (int)(kHours.endMinute / 60 - 12), (int)(kHours.endMinute % 60),
           !known ? "time unknown" : sched ? "on now" : "off now");
}

static void printStatus() {
    uint64_t in = show_->usIntoPattern() / 1000000;
    uint64_t up = time_us_64() / 1000000;
    printf("House string: %d %s %llu:%02llu", show_->current() + 1,
           show_->name(show_->current()), (unsigned long long)(in / 60),
           (unsigned long long)(in % 60));
    if (show_->isHeld()) {
        printf(" [HELD: N to go on]");
    } else {
        printf("/%lu:00", (unsigned long)(show_->patternSeconds() / 60));
    }
    printf(" (%d of %d) | brightness %d | up %llu:%02llu:%02llu\n",
           show_->current() + 1, show_->inLoop(), canvas->getBrightness(),
           (unsigned long long)(up / 3600), (unsigned long long)(up / 60 % 60),
           (unsigned long long)(up % 60));
    TimeStatus ts = TimeService::status();
    const char* host = TimeService::hostName();
    printf("      WiFi: %s%s%s%s\n",
           !ts.radioOk ? "no radio"
           : ts.wifiUp ? "up"
                       : "down",
           host[0] ? " (" : "", host, host[0] ? ".local)" : "");
    printPower();
    if (solid) {
        printf("      In Home Assistant's SOLID COLOR %u,%u,%u (N ends it)\n",
               solidColor.r, solidColor.g, solidColor.b);
    }
    HomeAssistant::printStatus();
    printDithering();
    printOrder();
    printf("      Build: %s\n", ShowDirector::buildVersion());
    TimeService::printHealth();
}

static void printHelp() {
    printf(
        "House string commands (type one and press Enter; + and - work at "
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
        "  O      color check (red, green, blue); again for the next order\n"
        "  X / W  lights off / on, until the schedule next changes (Alexa:\n"
        "         \"" ALEXA_NAME "\" does these too)\n"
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
        case 'D':
        case 'd':
            cycleDithering();
            break;
        case 'O':
        case 'o':
            colorCheck();
            break;
        case 'X':
        case 'x':
            override_ = Override::OFF;
            printf("Lights off until the schedule next turns them on\n");
            break;
        case 'W':
        case 'w':
            override_ = Override::ON;
            printf("Lights on until the schedule next turns them off\n");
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
// the string is a light called HA_NAME there, with on/off (X / W), brightness
// (B), a color (the whole string in that one color, until another effect or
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
// The phone page (http://housestring.local/): a button per pattern, built
// from the list once it's made, plus next/back, brightness and status. Each
// button sends a command (GET /cmd?c=J) and shows what it printed.
static char webPage[6144];

static void buildWebPage() {
    int n = snprintf(webPage, sizeof webPage, "%s",
        "<!DOCTYPE html><html><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        SHOW_FAVICON_TREE
        "<title>House string</title><style>"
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
        "</style></head><body><h1>&#127876; House string</h1>"
        "<div class=row><button onclick=\"c('K')\">&#9664; Back</button>"
        "<button onclick=\"c('J')\">Next &#9654;</button></div>"
        "<div class=row><button onclick=\"c('-')\">Dimmer</button>"
        "<button onclick=\"c('+')\">Brighter</button></div>"
        "<div class=row><button onclick=\"c('X')\">Lights off</button>"
        "<button onclick=\"c('W')\">Lights on</button></div>"
        "<div class=row><button onclick=\"c('N')\">Go round the loop</button>"
        "<button onclick=\"c('S')\">Status</button></div>"
        "<pre id=o></pre><div class=p>");
    for (int i = 0; i < show_->inLoop() && n < (int)sizeof webPage - 200;
         i++) {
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
    homeAssistantPoll(show_->inLoop());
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
    printf("ShowHouseString: %d bulbs on GP%d\n", NUM_BULBS, DATA_PIN);

    //
    // Core 1 first, as in every show firmware: it sets the radio up and
    // claims its PIO state machine before the LEDs claim theirs.
    TimeService::start();

    canvas = new Canvas(NUM_BULBS);
    strip = new Strip(DATA_PIN, NUM_BULBS);
    strip->setColorOrder(COLOR_ORDER);
    canvas->add(strip);
    canvas->setBrightness(BRIGHTNESS);
    canvas->setDithering(true);
    canvas->getRenderer()->setDitherMin(DITHER_MIN);
    canvas->setup();
    canvas->clear();
    canvas->show();

    HouseAnimator animator(canvas);
    show_ = &animator;

    const RGB red(255, 18, 0);
    const RGB green(0, 170, 25);
    const RGB white(255, 190, 120);  // whiter than WarmWhite, for candy canes
    const RGB gold(255, 130, 10);
    const RGB dark = RGB::Black;
    const RGB& warmWhite = ClassicLights::WarmWhite;
    const std::vector<RGB>& multi = ClassicLights::Multicolor;

    //
    // Calm patterns and chases taking turns, about half an hour round. The
    // vibe is Nat King Cole's The Christmas Song (Steve): every chase is a
    // slow glow from bulb to bulb, nothing that ticks or blinks.
    add(new ClassicLights(canvas, multi), "Multicolor", 3);

    BulbChase* redGreen = new BulbChase(canvas, {red, red, green, green},
                                        ChaseMode::CRAWL, 2400);
    redGreen->setSoftness(220);
    add(redGreen, "Red-green chase", 2);

    ClassicLights* twinkle =
        new ClassicLights(canvas, multi, ClassicMode::TWINKLE);
    twinkle->setTwinkles(4);  // 4 a second on 100 bulbs
    add(twinkle, "Multi twinkle", 3);

    BulbChase* cane = new BulbChase(canvas, {red, red, red, white, white, white},
                                    ChaseMode::CRAWL, 2000);
    cane->setSoftness(220);
    add(cane, "Candy cane", 2);

    ClassicLights* sloGlo =
        new ClassicLights(canvas, multi, ClassicMode::SLO_GLO);
    sloGlo->setPeriodMs(16000);
    add(sloGlo, "Slo-glo", 2);

    BulbChase* wipe = new BulbChase(canvas, {red, green, warmWhite},
                                    ChaseMode::WIPE, 200);
    wipe->setSoftness(255);   // each bulb glows on as the fill reaches it
    wipe->setHoldSteps(15);   // 20 s filling, 3 s resting full
    add(wipe, "Christmas wipe", 2);

    //
    // The wipe with the next color already on its way while the last is
    // still filling (Steve): bands of 30 bulbs each of red, green and warm
    // white gliding along a bulb every 250 ms, so a new color sets out from
    // the controller every 7.5 s.
    std::vector<RGB> bands;
    for (const RGB& c : {red, green, warmWhite}) {
        bands.insert(bands.end(), 30, c);
    }
    BulbChase* wipe2 = new BulbChase(canvas, bands, ChaseMode::CRAWL, 250);
    wipe2->setSoftness(255);
    add(wipe2, "Christmas wipe 2", 2);

    add(new Starlight(canvas, RGB(213, 150, 20), RGB(255, 240, 200), 4),
        "Starlight", 3);

    BulbChase* crawl = new BulbChase(canvas, multi, ChaseMode::CRAWL, 2600);
    crawl->setSoftness(220);
    add(crawl, "Multi crawl", 2);

    //
    // A slow, languid marquee: every third bulb lit, each step a long glow
    // from one bulb to the next (Steve: the quick one was too busy indoors).
    BulbChase* marquee =
        new BulbChase(canvas, {gold, dark, dark}, ChaseMode::CRAWL, 2200);
    marquee->setSoftness(230);
    add(marquee, "Gold marquee", 2);

    //
    // The old flasher's "alternate", slowed to a breath: odd and even bulbs
    // trade red and green, fading through dim over most of 5 s.
    BulbChase* swap =
        new BulbChase(canvas, {red, green}, ChaseMode::CRAWL, 5000);
    swap->setSoftness(255);
    add(swap, "Red-green flash", 2);

    std::vector<RGB> warm = {warmWhite};
    ClassicLights* warmTwinkle =
        new ClassicLights(canvas, warm, ClassicMode::TWINKLE);
    warmTwinkle->setTwinkles(3);
    add(warmTwinkle, "Warm twinkle", 3);

    //
    // Old C9s twinkling, with the string resting at a dim warm glow.
    TwinkleFox* c9 = new TwinkleFox(canvas, 2, 6, 600);
    c9->addPalette(RetroC9Palette);
    c9->setBackground(RGB(12, 5, 1));
    add(c9, "C9 twinkle", 3);

    //
    // Not in the loop: O shows it, to find the string's color order.
    checkPattern = show_->count();
    add(new BulbChase(canvas, {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255),
                               dark, dark},
                      ChaseMode::CRAWL, 0),
        "Color check", 0);

    buildWebPage();
    RemoteCommands::setWebPage(webPage);
    RemoteCommands::setAlexa(ALEXA_NAME);
    serveHomeAssistant(show_->inLoop());

    printOrder();
    printHelp();

    animator.init();
    while (true) {
        bool on = wantOn();
        if (on != lightsOn) {
            lightsOn = on;
            printf("Lights %s\n", on ? "on" : "off");
            if (on) {
                //
                // Fade back in from black where the loop left off.
                show_->go(show_->current());
            }
        }
        if (lightsOn && solid) {
            canvas->fill(solidColor);
            canvas->show();
            sleep_ms(1000 / FPS);
        } else if (lightsOn) {
            animator.step();
        } else {
            canvas->clear();
            canvas->show();
            sleep_ms(1000 / FPS);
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
