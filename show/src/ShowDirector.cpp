#include "ShowDirector.h"

#include <stdio.h>
#include <stdlib.h>

#include "pico/stdlib.h"
#include "HomeAssistant.h"
#include "ShowLog.h"
#include "ShowRemote.h"
#include "show_version.h"

namespace show {

void ShowDirector::sampleMissedFrames() {
    if (missedFrames == nullptr) {
        return;
    }
    uint64_t now = time_us_64();
    if (missedWindowUs == 0) {
        missedWindowUs = now;
        missedWindowBase = *missedFrames;
    } else if (now - missedWindowUs >= 60 * 1000000ull) {
        missedLastMinute = (int)(*missedFrames - missedWindowBase);
        missedWindowBase = *missedFrames;
        missedWindowUs = now;
    }
}

void ShowDirector::printFrames() {
    if (missedFrames == nullptr || shownFrames == nullptr) {
        return;
    }
    uint missed = *missedFrames;
    uint frames = *shownFrames;
    printf("     Frames: %u missed of %u since boot (%.2f%%)", missed, frames,
           frames > 0 ? 100.0 * missed / frames : 0.0);
    if (missedLastMinute >= 0) {
        printf(", %d in the last minute", missedLastMinute);
    }
    printf("\n");
}

bool ShowDirector::update(uint64_t frameUs) {
    TimeService::noteFrame();
    sampleMissedFrames();
    if (playlist != nullptr) {
        if (strandTest != 0 && time_us_64() >= strandTestEndUs) {
            setStrandTest(0, "20 minutes are up");
        }
        if (playStartUs < 0) {
            playStartUs = (int64_t)frameUs;
        }
        if (pinned >= 0) {
            //
            // Held on one entry (G): it plays on and on from when it was
            // picked, fading in once.
            const ReelScene& e = playlist[pinned];
            pos = {};
            pos.on = true;
            pos.scene = e.id;
            pos.reelFlags = e.flags;
            pos.seconds = e.seconds;
            pos.sceneStartUs = pinnedAtUs;
            pos.usIntoScene = (int64_t)frameUs - pinnedAtUs;
            pos.level = pos.usIntoScene <= 0         ? 0
                        : pos.usIntoScene >= kFadeUs ? 255
                                                     : (uint8_t)(pos.usIntoScene * 255 / kFadeUs);
            playIndex = pinned;
        } else {
            pos = locatePlaylist((int64_t)frameUs, playStartUs, playlist,
                                 playlistLen, 0, &playIndex);
        }
        bool starts = pos.on && (!wasOn || pos.scene != scene ||
                                 pos.sceneStartUs != sceneStartUs);
        if (starts) {
            scene = pos.scene;
            sceneStartUs = pos.sceneStartUs;
        }
        if (starts || time_us_64() - lastStatusUs > 60 * 1000000ull) {
            printStatus();
            lastStatusUs = time_us_64();
        }
        wasOn = pos.on;
        return starts;
    }
    int64_t cue;
    if (TimeService::takeReelCue(cue)) {
        if (cue > 0) {
            startReel(cue, "show/reel.py");
        } else if (reel) {
            stopReel("show/reel.py said off");
        }
    }
    if (reel && (int64_t)frameUs >= reelEndUs) {
        stopReel("30 minutes are up");
    }
    int px;
    if (TimeService::takeRulerCue(px) && hasRuler) {
        if (px > 0 && strandTest != 0) {
            setStrandTest(0, "show/ruler.py");
        }
        setRuler(px, "show/ruler.py");
    }
    if (rulerPx > 0 && time_us_64() >= rulerEndUs) {
        setRuler(0, "20 minutes are up");
    }
    if (strandTest != 0 && time_us_64() >= strandTestEndUs) {
        setStrandTest(0, "20 minutes are up");
    }
    frameTimeUs = (int64_t)frameUs;
    if (dryRunMidnightUs != 0 &&
        frameTimeUs >= newYearLightsOffUs(dryRunMidnightUs) + kFadeUs) {
        //
        // The pretend New Year's show is over: back to the real time, so a
        // forgotten dry run doesn't leave the prop a day out.
        dryRunMidnightUs = 0;
        clock.setTestOffsetUs(0);
        showLog("New Year: the dry run's over; back to the real time");
    }
    reelPlaying = reel && (int64_t)frameUs >= reelStartUs;
    pos = reelPlaying ? locateReel(frameTimeUs, reelStartUs)
                      : locate(frameTimeUs, hours, alwaysOn);
    if (haPower != HaPower::NONE) {
        //
        // Home Assistant's on or off, until the schedule next changes.
        bool sched = scheduleSaysOn(frameTimeUs);
        if (sched != haScheduled) {
            haPower = HaPower::NONE;
            showLog("Home Assistant: the schedule turned the lights %s, so "
                    "it's in charge again",
                    sched ? "on" : "off");
        } else if (haPower == HaPower::OFF) {
            pos.on = false;
            pos.level = 0;
        } else if (!pos.on && !reelPlaying) {
            pos = locate(frameTimeUs, hours, true);
        }
    }
    if (!clock.valid()) {
        //
        // Until we know the time, stay dark rather than guess.
        pos.on = false;
        pos.level = 0;
    }
    bool starts = pos.on && (!wasOn || pos.scene != scene ||
                             pos.sceneStartUs != sceneStartUs || restartScene);
    if (pos.on) {
        restartScene = false;
    }
    if (starts) {
        scene = pos.scene;
        sceneStartUs = pos.sceneStartUs;
    }
    if (starts || pos.on != wasOn) {
        printStatus();
        lastStatusUs = time_us_64();
    } else if (time_us_64() - lastStatusUs > 60 * 1000000ull) {
        printStatus();
        lastStatusUs = time_us_64();
    }
    wasOn = pos.on;
    return starts;
}

static void printDuration(int64_t us) {
    int64_t s = us / kUsPerSecond;
    printf("%d:%02d", (int)(s / 60), (int)(s % 60));
}

void ShowDirector::printLocal(int64_t unixUs) {
    char t[12];
    formatLocal(unixUs, t, sizeof t);
    printf("%s", t);
}

void ShowDirector::formatLocal(int64_t unixUs, char* buf, int size) {
    int y, mo, d, h, mi, s;
    localTime(unixUs, hours.utcOffsetMinutes, y, mo, d, h, mi, s);
    snprintf(buf, size, "%02d:%02d:%02d", h, mi, s);
}

void ShowDirector::startReel(int64_t startUs, const char* from) {
    //
    // The reel goes by the shared clock, so this prop's own G offset has to
    // go for it to be in step with the others.
    dryRunMidnightUs = 0;
    clock.setTestOffsetUs(0);
    int64_t now = clock.nowUs();
    reel = true;
    reelStartUs = startUs;
    reelEndUs = (startUs > now ? startUs : now) + kReelMaxUs;
    char from_[12], until[12];
    formatLocal(startUs, from_, sizeof from_);
    formatLocal(reelEndUs, until, sizeof until);
    showLog("Reel: the showcase reel (%lu s round) from %s (%s), until %s or N",
            (unsigned long)kReelSeconds, from_, from, until);
}

void ShowDirector::setRuler(int pixels, const char* from) {
    if (pixels < 0) {
        pixels = 0;
    }
    if (pixels == rulerPx) {
        if (pixels > 0) {
            rulerEndUs = time_us_64() + 20 * 60 * 1000000ull;
        }
        return;
    }
    if (pixels > 0) {
        rulerEndUs = time_us_64() + 20 * 60 * 1000000ull;
        showLog("Ruler: the bottom %d pixels of every strand (%s), for 20 "
                "minutes or R",
                pixels, from);
    } else {
        showLog("Ruler: off (%s); back to the show", from);
        //
        // Start whatever scene is on again, since the ruler drew over it.
        scene = -1;
        wasOn = false;
    }
    rulerPx = pixels;
}

// The strand colors, by strand number from 0: red, green, blue, ...
static const char* const kStrandColorNames[] = {"red", "green", "blue"};

void ShowDirector::setStrandTest(int mode, const char* from) {
    if (mode != 0) {
        strandTestEndUs = time_us_64() + 20 * 60 * 1000000ull;
        if (rulerPx > 0) {
            rulerPx = 0;
        }
    }
    if (mode == strandTest) {
        if (mode == -1) {
            printStrandColors();
        }
        return;
    }
    strandTest = mode;
    if (mode == -1) {
        showLog("Strands: every strand red, green, blue, ... (%s), for 20 "
                "minutes or O off",
                from);
        printStrandColors();
    } else if (mode > 0 && mode == topperStrandNumber()) {
        showLog("Strands: the star (strand %d) alone, white (%s), for 20 "
                "minutes or O off",
                mode, from);
        printf(">>> STAR ALONE (strand %d)\n", mode);
    } else if (mode > 0) {
        showLog("Strands: strand %d alone, white (%s), for 20 minutes or O "
                "off",
                mode, from);
        printf(">>> STRAND %d ALONE (output board %d, terminal %d)\n", mode,
               (mode - 1) / 8 + 1, (mode - 1) % 8 + 1);
        printf("If a second strand lights too, it's getting strand %d's data.\n",
               mode);
    } else {
        showLog("Strands: off (%s); back to the show", from);
        //
        // Start whatever scene is on again, since the test drew over it.
        scene = -1;
        wasOn = false;
    }
}

void ShowDirector::printStrandColors() {
    printf("Strand colors, from the left as seen from the street (output "
           "board, terminal):\n");
    for (int s = 0; s < strandCount; s++) {
        if (s % 8 == 0) {
            printf("  board %d:", s / 8 + 1);
        }
        printf(" %2d %-5s", s + 1, kStrandColorNames[s % 3]);
        if (s % 8 == 7 || s == strandCount - 1) {
            printf("\n");
        }
    }
    if (topperStrand) {
        printf("  star:     %2d %-5s (O %d lights it alone)\n",
               strandCount + 1, kStrandColorNames[strandCount % 3],
               strandCount + 1);
    }
    if (strandCount > 8) {
        printf("Strands 1, 9, 17, ... (the first on each board) have a white "
               "band halfway up.\n");
    }
    printf("Two neighbors the same color: the right one is showing the left "
           "one's data.\n");
}

void ShowDirector::stopReel(const char* why) {
    reel = false;
    showLog("Reel: off (%s); back to the show", why);
}

int ShowDirector::newYearYear() const {
    int64_t midnight = newYearMidnight();
    if (midnight == 0) {
        return 0;
    }
    int y, mo, d, h, mi, s;
    localTime(midnight, hours.utcOffsetMinutes, y, mo, d, h, mi, s);
    return y;
}

uint8_t ShowDirector::newYearLevel() const {
    int64_t midnight = newYearMidnight();
    if (midnight == 0) {
        return 0;
    }
    uint8_t in = fadeLevel(frameTimeUs - (midnight - newYearCountdownUs));
    uint8_t out = fadeLevel(newYearLightsOffUs(midnight) - frameTimeUs);
    return in < out ? in : out;
}

const char* ShowDirector::buildVersion() { return SHOW_BUILD_VERSION; }

static void printBuild() {
    printf("      Build: %s (%s)\n", SHOW_BUILD_VERSION, SHOW_BUILD_DATE);
}

void ShowDirector::printStatus() {
    if (playlist != nullptr) {
        printPlaylistStatus();
        return;
    }
    TimeStatus ts = TimeService::status();
    if (ts.source == TimeSource::NONE) {
        printf("Show: dark, waiting for the time (rtc %s, wifi %s)\n",
               ts.rtcOk ? "ok" : "none", ts.wifiUp ? "up" : "down");
        printBuild();
        return;
    }
    int y, mo, d, h, mi, s;
    localTime(clock.nowUs(), hours.utcOffsetMinutes, y, mo, d, h, mi, s);
    printf("Show: %04d-%02d-%02d %02d:%02d:%02d local | ", y, mo, d, h, mi, s);
    if (pos.on) {
        static const char* const kGames[] = {"", "Candy cane (Snake)",
                                             "Candy cane (Tetris)"};
        int game = hasArcade ? arcadeGame() : 0;
        printf("%s ", (pos.reelFlags & REEL_MENORAH) ? "Menorah"
                      : santaFace()                  ? "Citgo (Santa's face)"
                      : game > 0                     ? kGames[game]
                                                     : kScenes[pos.scene].name);
        printDuration(pos.usIntoScene);
        printf("/");
        printDuration((int64_t)pos.seconds * kUsPerSecond);
        printf(" level %d", pos.level);
    } else if (reelPlaying) {
        printf("black between reels");
    } else {
        printf("dark (on %02d:%02d to %02d:%02d)", (int)(hours.startMinute / 60),
               (int)(hours.startMinute % 60), (int)(hours.endMinute / 60),
               (int)(hours.endMinute % 60));
    }
    if (hasMenorah && hanukkahNight() > 0) {
        printf(" | Hanukkah night %d%s", hanukkahNight(),
               nightOverride > 0 ? " (M)" : "");
    }
    int64_t midnight = newYearMidnight();
    if (midnight != 0) {
        int64_t left = midnight - clock.nowUs();
        if (left > 0) {
            printf(" | New Year's Eve: ");
            int64_t sec = left / kUsPerSecond;
            printf("%d:%02d:%02d to midnight", (int)(sec / 3600),
                   (int)(sec / 60 % 60), (int)(sec % 60));
        } else {
            printf(" | Happy New Year!");
        }
        if (newYear()) {
            printf(" (countdown on the tree)");
        } else if (hasNewYear && left > newYearCountdownUs) {
            printf(" (the tree's countdown starts %d s before)",
                   (int)(newYearCountdownUs / kUsPerSecond));
        }
    }
    if (reelPlaying) {
        printf(" [REEL, time round %d]", reelRound(clock.nowUs(), reelStartUs));
    } else if (reel) {
        printf(" [REEL from ");
        printLocal(reelStartUs);
        printf("]");
    }
    if (alwaysOn) {
        printf(" [always on]");
    }
    if (haPower != HaPower::NONE) {
        printf(haPower == HaPower::ON
                   ? " [ON from Home Assistant until the schedule changes]"
                   : " [OFF from Home Assistant until the schedule changes]");
    }
    if (solid) {
        printf(" [SOLID COLOR %u,%u,%u]", solidRgb[0], solidRgb[1],
               solidRgb[2]);
    }
    if (userBrightness > 0) {
        printf(" [brightness %u]", userBrightness);
    }
    if (clock.getTestOffsetUs() != 0) {
        printf(dryRunMidnightUs != 0 ? " [OUT OF STEP: Y]"
                                     : " [OUT OF STEP: G]");
    }
    uint64_t now = time_us_64();
    printf(" | time from %s %llu s ago", sourceName(ts.source),
           (unsigned long long)((now - ts.syncedAtUs) / 1000000));
    if (ts.ntpGood > 0) {
        printf(", last NTP %llu min ago moved it %+.1f ms (rtt %.1f ms)",
               (unsigned long long)((now - ts.ntpAtUs) / 60000000),
               ts.ntpStepUs / 1000.0, ts.ntpRttUs / 1000.0);
    }
    printf(", last RTC read moved it %+.1f ms", ts.rtcStepUs / 1000.0);
    printf(" | rtc %s, wifi %s, NTP synced %lu",
           ts.rtcOk ? "ok" : "NONE",
           ts.radioOk ? (ts.wifiUp ? "up" : "down") : "no radio",
           (unsigned long)ts.ntpGood);
    //
    // Only mention failures when there are some, so a healthy status line
    // doesn't end in "failed".
    if (ts.ntpBad > 0) {
        printf(" (%lu FAILED)", (unsigned long)ts.ntpBad);
    }
    printf("\n");
    if (ts.ota) {
        static const char* const slots[] = {"A", "B"};
        if (ts.otaSlot < 0 || ts.otaSlot > 1) {
            printf("      OTA: no partition table, so no updates over WiFi "
                   "(see show/OTA.md)\n");
        } else {
            printf("      OTA: %s.local, slot %s, %s, update server %s",
                   TimeService::hostName(), slots[ts.otaSlot],
                   ts.otaTrial ? "TRIAL (not committed yet)" : "committed",
                   ts.otaListening ? "listening" : "not up");
            if (ts.otaFailures > 0) {
                printf(" (%lu pushes FAILED)", (unsigned long)ts.otaFailures);
            }
            printf("\n");
        }
    }
    if (servesHomeAssistant) {
        HomeAssistant::printStatus();
    }
    printFrames();
    printBuild();
    TimeService::printHealth();
}

void ShowDirector::printHelp() {
    if (playlist != nullptr) {
        printPlaylistHelp();
        return;
    }
    printf("Show commands (type one and press Enter), build %s:\n",
           SHOW_BUILD_VERSION);
    printf("  S    status: the time, the scene, and whether it's show hours\n");
    printf("  G n  jump to scene n (1-%d) and stay on (out of step with the\n"
           "       other props until N)\n",
           NUM_SCENES);
    printf("  A    stay on all the time, ignoring the show hours\n");
    printf("  N    back to normal: the schedule, in step with the other "
           "props\n");
    printf("  T    sync the clock with NTP now (WiFi builds)\n");
    printf("  L    print the log (it survives a reboot, so after one the\n"
           "       lines before it are there too)\n");
    if (hasMenorah) {
        printf("  M    Hanukkah's scene now (out of step until N): the menorah\n"
               "       on the tree with tonight's candles, or all 8 if it isn't\n"
               "       Hanukkah; blue and white on the arches, mini tree and stars\n");
        printf("  M n  the same with n candles (1-8); until N, every Hanukkah\n"
               "       scene lights n\n");
    }
    if (hasSanta) {
        printf("  F    Santa and his reindeer fly across the tree now, in %s\n"
               "       (out of step until N)\n",
               kScenes[santaScene].name);
    }
    printf("  C    the Citgo scene now (out of step until N)\n");
    if (hasSantaFace) {
        printf("  H    the Citgo scene now with Santa's face in place of the\n"
               "       sign (out of step until N); they take turns in the show\n");
    } else {
        printf("  H    the Citgo scene now, Santa's face's turn (the MegaTree\n"
               "       shows Santa's face; out of step until N)\n");
    }
    if (hasArcade) {
        printf("  P n  Candy cane now with Snake (P 1) or Tetris (P 2) playing\n"
               "       itself on the tree in its place (P alone: the other one\n"
               "       from last time), out of step until N; about one Candy\n"
               "       cane in 3 has one anyway\n");
    } else {
        printf("  P n  Candy cane now, a game's turn on the MegaTree (P 1 Snake,\n"
               "       P 2 Tetris), out of step until N\n");
    }
    printf("  W    Leap now, in rainbow colors (W 2: Leap2), out of step\n"
           "       until N (about one Leap in 4 is a rainbow anyway)\n");
    printf("  V    the showcase reel, every scene short (%lu s round), on\n"
           "       this prop alone from the next whole minute; show/reel.py\n"
           "       starts it on every prop at once; N stops it\n",
           (unsigned long)kReelSeconds);
    if (hasRuler) {
        printf("  R n  light the bottom n pixels of every strand in blocks of 5\n"
               "       (red, white, green, white, ...) to count the ones on the\n"
               "       ground; R stops it; show/ruler.py does it over WiFi\n");
    }
    if (strandCount > 0) {
        printf("  O    strand colors: every strand red, green, blue, ... from\n"
               "       the left, so a duplicated strand shows as two of a\n"
               "       color side by side; prints which strand is which\n");
        printf("  O n  strand n (1-%d) alone, in white; O off (or N) stops\n"
               "       either; they stop themselves after 20 minutes\n",
               topperStrand ? strandCount + 1 : strandCount);
        if (topperStrand) {
            printf("       (the star is strand %d)\n", strandCount + 1);
        }
    }
    printf("  Y n  New Year's Eve dry run: this prop's clock to n seconds\n"
           "       (Y alone: 60) before midnight on the coming New Year's\n"
           "       Eve%s; out of step until N, and back to the real time\n"
           "       by itself at a quarter past that pretend midnight\n",
           hasNewYear ? " (Y 6100 for the start of the tree's countdown)"
                      : "");
    printf("  ?    this help\n");
#if SHOW_WIFI
    printf("Over WiFi too: show/cmd.py, or nc %s.local %u\n",
           TimeService::hostName()[0] ? TimeService::hostName() : "<prop>",
           (unsigned)RemoteCommands::kPort);
    if (servesWebPage) {
        printf("Phone page: http://%s.local/\n",
               TimeService::hostName()[0] ? TimeService::hostName() : "<prop>");
    }
#endif
    printf("Show hours: %02d:%02d to %02d:%02d local (UTC%+d), dark otherwise\n",
           (int)(hours.startMinute / 60), (int)(hours.startMinute % 60),
           (int)(hours.endMinute / 60), (int)(hours.endMinute % 60),
           (int)(hours.utcOffsetMinutes / 60));
    if (hasMenorah) {
        printf("Hanukkah: the menorah, and blue and white on the other\n"
               "          props, plays in %s from %d-%02d-%02d for 8 nights\n",
               kScenes[GREETINGS].name, kHanukkahYear, kHanukkahMonth,
               kHanukkahDay);
    }
    printf("New Year's Eve: on until %d minutes after midnight%s\n",
           (int)(kNewYearCelebrateSeconds / 60),
           hasNewYear ? "; the tree counts down (one pixel a second) and "
                        "has fireworks"
                      : "");
    if (hasSanta) {
        printf("Santa: ");
        if (santaFirstUs < 0) {
            printf("only on F");
        } else {
            printf("flies over %s at", kScenes[santaScene].name);
            int64_t sceneUs = (int64_t)kScenes[santaScene].seconds * kUsPerSecond;
            for (int64_t t = santaFirstUs; t + santaFlightUs <= sceneUs;
                 t += santaEveryUs) {
                printf(" ");
                printDuration(t);
                if (santaEveryUs <= 0) {
                    break;
                }
            }
        }
        printf(" (%d s each)\n", (int)(santaFlightUs / kUsPerSecond));
    }
    printf("Scenes:");
    for (int i = 0; i < NUM_SCENES; i++) {
        printf(" %d %s (%lu s)%s", i + 1, kScenes[i].name,
               (unsigned long)kScenes[i].seconds, i + 1 < NUM_SCENES ? "," : "\n");
    }
}

//
// The phone page (serveWebPage). Each button sends a command (GET
// /cmd?c=F) and shows what it printed, then the status. Built once, on the
// heap, from what this prop has turned on; it stays for good.
#if SHOW_WIFI
namespace {

struct PageWriter {
    char* buf;
    int size;
    int n = 0;
    void add(const char* text) {
        if (n < size - 1) {
            n += snprintf(buf + n, size - n, "%s", text);
        }
    }
    void button(const char* cmd, const char* label) {
        if (n < size - 1) {
            n += snprintf(buf + n, size - n,
                          "<button onclick=\"c('%s')\">%s</button>", cmd,
                          label);
        }
    }
};

}  // namespace
#endif

void ShowDirector::serveWebPage(const char* title) {
#if SHOW_WIFI
    if (playlist != nullptr) {
        return;
    }
    static constexpr int kPageSize = 6144;
    char* page = (char*)malloc(kPageSize);
    if (page == nullptr) {
        showLog("Web: no room for the page");
        return;
    }
    PageWriter w{page, kPageSize};
    w.add("<!DOCTYPE html><html><head><meta charset=utf-8>"
          "<meta name=viewport content='width=device-width,initial-scale=1'>"
          SHOW_FAVICON_TREE "<title>");
    w.add(title);
    w.add("</title><style>"
          "body{font-family:-apple-system,system-ui,sans-serif;margin:16px;"
          "background:#0f1a12;color:#eef3e8}"
          "h1{font-size:1.3em;margin:0 0 4px;color:#ffd36b}"
          "h2{font-size:.95em;margin:14px 0 6px;color:#9fc29a;font-weight:600}"
          "p{margin:0 0 12px;font-size:.85em;color:#9fb39b}"
          ".row{display:flex;gap:8px;margin-bottom:8px}"
          ".row button{flex:1}"
          "button{font-size:1.05em;padding:14px 6px;border:0;"
          "border-radius:10px;background:#21402a;color:#eef3e8}"
          "button:active{background:#3f7a4f}"
          "button.n{background:#7a1f1f}button.n:active{background:#a83232}"
          ".g{display:grid;grid-template-columns:1fr 1fr;gap:8px}"
          "pre{white-space:pre-wrap;font-size:.85em;background:#08100a;"
          "padding:10px;border-radius:8px;min-height:3em}"
          "</style></head><body><h1>&#127876; ");
    w.add(title);
    w.add("</h1><p>The buttons take this prop out of step with the others "
          "until Back in step.</p>"
          "<div class=row><button class=n onclick=\"c('N')\">"
          "Back in step</button>"
          "<button onclick=\"c('S')\">Status</button></div>"
          "<div class=row><button onclick=\"c('V')\">"
          "&#127909; Showcase reel (from the next minute; Back in step "
          "stops it)</button></div>"
          "<pre id=o></pre>");
    //
    // The specials this prop has.
    w.add("<h2>Now</h2><div class=g>");
    if (hasSanta) {
        w.button("F", "&#127877; Santa flies");
    }
    if (hasSantaFace) {
        w.button("H", "Santa's face");
    }
    w.button("C", "Citgo");
    if (hasMenorah) {
        w.button("M", "&#128367; Menorah");
    }
    if (hasArcade) {
        w.button("P 1", "&#128013; Snake");
        w.button("P 2", "Tetris");
    }
    w.button("W", "&#127752; Rainbow Leap");
    w.button("W 2", "&#127752; Rainbow Leap2");
    if (hasNewYear) {
        w.button("Y", "&#127878; New Year (last minute)");
    }
    w.button("A", "Stay on (ignore show hours)");
    w.add("</div><h2>Scenes</h2><div class=g>");
    for (int i = 0; i < NUM_SCENES; i++) {
        char cmd[8];
        char label[40];
        snprintf(cmd, sizeof cmd, "G %d", i + 1);
        snprintf(label, sizeof label, "%d. %s", i + 1, kScenes[i].name);
        w.button(cmd, label);
    }
    w.add("</div><script>"
          "function c(x){fetch('/cmd?c='+encodeURIComponent(x))"
          ".then(r=>r.text()).then(t=>{if(x!='S')return fetch('/cmd?c=S')"
          ".then(r=>r.text()).then(s=>t+s);return t})"
          ".then(t=>{document.getElementById('o').textContent=t})"
          ".catch(e=>{document.getElementById('o').textContent="
          "'No answer: '+e})}"
          "c('S')</script></body></html>");
    if (w.n >= kPageSize - 1) {
        showLog("Web: the page didn't fit in %d bytes", kPageSize);
        free(page);
        return;
    }
    RemoteCommands::setWebPage(page);
    servesWebPage = true;
#else
    (void)title;
#endif
}

void ShowDirector::goToScene(SceneId id) {
    dryRunMidnightUs = 0;
    clock.setTestOffsetUs(0);
    int64_t now = clock.nowUs();
    Position p = locate(now, hours, true);
    //
    // Back to the start of this loop, then forward to the scene.
    int64_t want = p.sceneStartUs;
    for (int i = 0; i < NUM_SCENES && kScenes[i].id != p.scene; i++) {
        want -= (int64_t)kScenes[i].seconds * kUsPerSecond;
    }
    for (int i = 0; i < NUM_SCENES && kScenes[i].id != id; i++) {
        want += (int64_t)kScenes[i].seconds * kUsPerSecond;
    }
    clock.setTestOffsetUs(want - now + kFadeUs);
    alwaysOn = true;
    if (haPower == HaPower::OFF) {
        haPower = HaPower::NONE;  // A scene asked for by hand comes on.
    }
}

void ShowDirector::command(const char* cmd) {
    while (*cmd == ' ') {
        cmd++;
    }
    if (playlist != nullptr) {
        playlistCommand(cmd);
        return;
    }
    switch (*cmd) {
        case 'S':
        case 's':
            printStatus();
            break;
        case 'L':
        case 'l':
            ShowLog::dump();
            break;
        case 'A':
        case 'a':
            alwaysOn = true;
            if (haPower == HaPower::OFF) {
                haPower = HaPower::NONE;
            }
            printf("Running all the time, ignoring the show hours\n");
            break;
        case 'G':
        case 'g': {
            int n = atoi(cmd + 1);
            if (n < 1 || n > NUM_SCENES) {
                printf("G needs a scene number from 1 to %d\n", NUM_SCENES);
                break;
            }
            santaFaceOverride = 0;
            arcadeOverride = kScenes[n - 1].id == CANDY_CANE ? -1 : 0;
            goToScene(kScenes[n - 1].id);
            printf("Going to %s (out of step with the other props until N)\n",
                   kScenes[n - 1].name);
            break;
        }
        case 'M':
        case 'm': {
            if (!hasMenorah) {
                printHelp();
                break;
            }
            int n = atoi(cmd + 1);
            if (n < 0 || n > 8) {
                printf("M takes a number of candles from 1 to 8\n");
                break;
            }
            if (n == 0) {
                nightOverride = 0;
                n = hanukkahNight();
                if (n == 0) {
                    n = 8;
                }
            }
            nightOverride = n;
            goToScene(GREETINGS);
            printf("Menorah with %d candle%s (out of step with the other props "
                   "until N)\n",
                   n, n == 1 ? "" : "s");
            break;
        }
        case 'F':
        case 'f':
            if (!hasSanta) {
                printHelp();
                break;
            }
            goToScene(santaScene);
            santaAsked = true;
            printf("Santa's on his way (out of step with the other props "
                   "until N)\n");
            break;
        case 'C':
        case 'c':
            santaFaceOverride = -1;
            goToScene(CITGO);
            printf("Going to Citgo (out of step with the other props until "
                   "N)\n");
            break;
        case 'H':
        case 'h':
            santaFaceOverride = 1;
            goToScene(CITGO);
            printf("Going to Citgo, Santa's face's turn (out of step with the "
                   "other props until N)\n");
            break;
        case 'P':
        case 'p': {
            int n = atoi(cmd + 1);
            if (n < 0 || n > 2) {
                printf("P takes 1 (Snake) or 2 (Tetris), or nothing\n");
                break;
            }
            if (n == 0) {
                n = lastArcade == 1 ? 2 : 1;
            }
            lastArcade = n;
            arcadeOverride = n;
            goToScene(CANDY_CANE);
            printf("Going to Candy cane, %s on the tree (out of step with the "
                   "other props until N)\n",
                   n == 1 ? "Snake" : "Tetris");
            break;
        }
        case 'W':
        case 'w': {
            bool two = atoi(cmd + 1) == 2;
            leapRainbow = true;
            goToScene(two ? LEAP2 : LEAP);
            printf("Going to %s, rainbow (out of step with the other props "
                   "until N)\n",
                   two ? "Leap2" : "Leap");
            break;
        }
        case 'V':
        case 'v': {
            //
            // From the next whole minute that's at least 5 s away, the way
            // show/reel.py picks a start.
            int64_t minuteUs = 60 * kUsPerSecond;
            int64_t now = clock.nowUs() - clock.getTestOffsetUs();
            int64_t start = (now + 5 * kUsPerSecond + minuteUs - 1) /
                            minuteUs * minuteUs;
            startReel(start, "V");
            break;
        }
        case 'R':
        case 'r':
            if (!hasRuler) {
                printHelp();
                break;
            }
            if (strandTest != 0) {
                setStrandTest(0, "R");
            }
            setRuler(atoi(cmd + 1), "R");
            break;
        case 'O':
        case 'o': {
            if (strandCount == 0) {
                printHelp();
                break;
            }
            const char* arg = cmd + 1;
            while (*arg == ' ') {
                arg++;
            }
            if (*arg == 0) {
                setStrandTest(-1, "O");
            } else if (*arg == 'o' || *arg == 'O' || *arg == '0') {
                setStrandTest(0, "O off");
            } else {
                int n = atoi(arg);
                int most = topperStrand ? strandCount + 1 : strandCount;
                if (n < 1 || n > most) {
                    printf("O n needs a strand number from 1 to %d (O alone "
                           "for the colors, O off to stop)\n",
                           most);
                    break;
                }
                setStrandTest(n, "O n");
            }
            break;
        }
        case 'Y':
        case 'y': {
            const char* arg = cmd + 1;
            while (*arg == ' ') {
                arg++;
            }
            int n = *arg ? atoi(arg) : 60;
            if (n < 1 || n > 12 * 3600) {
                printf("Y takes how many seconds before midnight to start, "
                       "1 to %d\n",
                       12 * 3600);
                break;
            }
            if (reel) {
                stopReel("Y");
            }
            clock.setTestOffsetUs(0);
            int64_t now = clock.nowUs();
            int64_t midnight = nextNewYearUs(now, hours.utcOffsetMinutes);
            clock.setTestOffsetUs(midnight - n * kUsPerSecond - now);
            dryRunMidnightUs = midnight;
            alwaysOn = false;
            char t[12];
            formatLocal(midnight - n * kUsPerSecond, t, sizeof t);
            showLog("New Year: dry run from %s, %d s before midnight (Y; out "
                    "of step until N)",
                    t, n);
            break;
        }
        case 'N':
        case 'n':
            if (reel) {
                stopReel("N");
            }
            dryRunMidnightUs = 0;
            clock.setTestOffsetUs(0);
            alwaysOn = false;
            nightOverride = 0;
            santaFaceOverride = 0;
            arcadeOverride = 0;
            leapRainbow = false;
            if (strandTest != 0) {
                setStrandTest(0, "N");
            }
            setHaPower(HaPower::NONE);
            setSolid(false);
            printf("Back to normal\n");
            break;
        case 'T':
        case 't':
            TimeService::requestNtp();
            printf("Asking for NTP\n");
            break;
        case 0:
            break;
        default:
            if (extraCommand == nullptr || !extraCommand(cmd)) {
                printHelp();
            }
    }
}

void ShowDirector::setPlaylist(const ReelScene* list, int n, uint32_t seed) {
    playlist = n > 0 ? list : nullptr;
    playlistLen = n;
    //
    // The playlist's clock is this board's own timer, moved on by a random
    // number of whole seconds (up to about three years): the picks that go
    // by the time a scene started (Leap's colors, the games) then differ
    // from one power on to the next, rather than replaying the same show.
    playBaseUs = (int64_t)(seed % 100000000u + 1000000u) * kUsPerSecond;
    playStartUs = -1;
    pinned = -1;
}

const char* ShowDirector::entryName(const ReelScene& e) const {
    if ((e.flags & REEL_ALT) && altNames[e.id] != nullptr) {
        return altNames[e.id];
    }
    if ((e.flags & REEL_RAINBOW) && e.id == LEAP) {
        return "Rainbow Leap";
    }
    if ((e.flags & REEL_RAINBOW) && e.id == LEAP2) {
        return "Rainbow Leap2";
    }
    if (e.flags & REEL_SNAKE) {
        return "Snake";
    }
    if (e.flags & REEL_TETRIS) {
        return "Tetris";
    }
    if (e.flags & REEL_SANTA_FACE) {
        return "Santa's face";
    }
    if (e.flags & REEL_MENORAH) {
        return "Menorah";
    }
    return kScenes[e.id].name;
}

int ShowDirector::findEntry(SceneId id, uint8_t flags) const {
    int any = -1;
    for (int i = 0; i < playlistLen; i++) {
        const ReelScene& e = playlist[i];
        if (flags != 0) {
            if (e.flags & flags) {
                return i;
            }
            continue;
        }
        if (e.id == id) {
            if ((e.flags & (REEL_SNAKE | REEL_TETRIS | REEL_SANTA_FACE |
                            REEL_MENORAH | REEL_ALT | REEL_RAINBOW)) == 0) {
                return i;
            }
            if (any < 0) {
                any = i;
            }
        }
    }
    return any;
}

void ShowDirector::goToEntry(int i, bool hold) {
    int64_t now = (int64_t)clockUs();
    if (hold) {
        pinned = i;
        pinnedAtUs = now;
    } else {
        pinned = -1;
    }
    //
    // Carrying on round the list from the start of entry i (or, after a
    // hold, from the start of the entry after it).
    int64_t offset = 0;
    int from = hold ? (i + 1) % playlistLen : i;
    for (int k = 0; k < from; k++) {
        offset += (int64_t)playlist[k].seconds * kUsPerSecond;
    }
    playStartUs = now - offset;
}

void ShowDirector::printPlaylistStatus() {
    uint64_t up = time_us_64() / 1000000;
    const ReelScene& e = playlist[playIndex];
    printf("Show: %s ", entryName(e));
    printDuration(pos.usIntoScene);
    if (pinned >= 0) {
        printf(" [HELD on %d: N to go on]", pinned + 1);
    } else {
        printf("/");
        printDuration((int64_t)pos.seconds * kUsPerSecond);
        printf(" (%d of %d)", playIndex + 1, playlistLen);
    }
    printf(" | brightness %d%s | up %llu:%02llu:%02llu",
           userBrightness ? userBrightness : ownBrightness,
           userBrightness ? " (set with B or +/-)" : "",
           (unsigned long long)(up / 3600), (unsigned long long)(up / 60 % 60),
           (unsigned long long)(up % 60));
    if (leapRainbow) {
        printf(" [rainbow Leap: W]");
    }
    printf("\n");
    printFrames();
    printBuild();
    TimeService::printHealth();
}

void ShowDirector::printPlaylistHelp() {
    printf("Show commands (type one and press Enter), build %s:\n",
           SHOW_BUILD_VERSION);
    printf("  S    status: the scene, how far in, the brightness\n");
    printf("  J    skip to the next scene\n");
    printf("  G n  go to scene n (1-%d) and stay on it\n", playlistLen);
    printf("  N    back to the list: carry on round from the next scene\n");
    printf("  B n  brightness n (1-255) until a reboot; B alone: back to the\n"
           "       firmware's own\n");
    printf("  + -  a step brighter or dimmer, straight away (no Enter)\n");
    if (hasSanta) {
        printf("  F    Santa and his reindeer fly across now, in %s\n",
               kScenes[santaScene].name);
    }
    if (findEntry(CITGO, REEL_SANTA_FACE) >= 0) {
        printf("  H    Santa's face now\n");
    }
    if (findEntry(CANDY_CANE, REEL_SNAKE) >= 0 ||
        findEntry(CANDY_CANE, REEL_TETRIS) >= 0) {
        printf("  P n  Snake (P 1) or Tetris (P 2) now\n");
    }
    printf("  W    Leap now in rainbow colors (W 2: Leap2), and from then on\n"
           "       until N\n");
    printf("  L    print the log (it survives a reboot)\n");
    if (strandCount > 0) {
        printf("  O    strand colors: every strand red, green, blue, ... in\n"
               "       order, the first of each 8 with a white band halfway\n"
               "       up; O n strand n (1-%d) alone, white; O off (or N) stops\n",
               strandCount);
    }
    if (extraHelp != nullptr) {
        printf("%s", extraHelp);
    }
    printf("  ?    this help\n");
    printf("Scenes, round and round from power on:\n");
    for (int i = 0; i < playlistLen; i++) {
        printf("  %2d %-13s %3lu s\n", i + 1, entryName(playlist[i]),
               (unsigned long)playlist[i].seconds);
    }
    printf("Once round: %lu s\n",
           (unsigned long)playlistSeconds(playlist, playlistLen, 0));
}

void ShowDirector::playlistCommand(const char* cmd) {
    int i;
    switch (*cmd) {
        case 'S':
        case 's':
            printStatus();
            break;
        case 'L':
        case 'l':
            ShowLog::dump();
            break;
        case 'J':
        case 'j':
            if (strandTest != 0) {
                setStrandTest(0, "J");
            }
            i = (playIndex + 1) % playlistLen;
            goToEntry(i, false);
            printf("Skipping to %s\n", entryName(playlist[i]));
            break;
        case 'G':
        case 'g':
            i = atoi(cmd + 1);
            if (i < 1 || i > playlistLen) {
                printf("G needs a scene number from 1 to %d (? lists them)\n",
                       playlistLen);
                break;
            }
            goToEntry(i - 1, true);
            printf("Holding %s (N carries on round)\n",
                   entryName(playlist[i - 1]));
            break;
        case 'N':
        case 'n':
            if (strandTest != 0) {
                setStrandTest(0, "N");
            }
            leapRainbow = false;
            nightOverride = 0;
            if (pinned >= 0) {
                i = pinned;
                goToEntry(i, true);
                pinned = -1;
                printf("Carrying on round the scenes\n");
            } else {
                printf("Already going round the scenes\n");
            }
            break;
        case 'B':
        case 'b':
            i = atoi(cmd + 1);
            if (i < 0 || i > 255) {
                printf("B takes a brightness from 1 to 255 (B alone for the "
                       "firmware's own)\n");
                break;
            }
            userBrightness = (uint8_t)i;
            if (i == 0) {
                printf("Brightness: the firmware's own\n");
            } else {
                printf("Brightness %d of 255 (until a reboot)\n", i);
            }
            break;
        case 'F':
        case 'f':
            i = hasSanta ? findEntry(santaScene, 0) : -1;
            if (i < 0) {
                printHelp();
                break;
            }
            goToEntry(i, false);
            santaAsked = true;
            printf("Santa's on his way\n");
            break;
        case 'H':
        case 'h':
            i = findEntry(CITGO, REEL_SANTA_FACE);
            if (i < 0) {
                printHelp();
                break;
            }
            goToEntry(i, false);
            printf("Going to Santa's face\n");
            break;
        case 'P':
        case 'p': {
            int n = atoi(cmd + 1);
            if (n == 0) {
                n = lastArcade == 1 ? 2 : 1;
            }
            i = findEntry(CANDY_CANE, n == 2 ? REEL_TETRIS : REEL_SNAKE);
            if (i < 0 || n > 2) {
                printHelp();
                break;
            }
            lastArcade = n;
            goToEntry(i, false);
            printf("Going to %s\n", n == 1 ? "Snake" : "Tetris");
            break;
        }
        case 'W':
        case 'w': {
            bool two = atoi(cmd + 1) == 2;
            i = findEntry(two ? LEAP2 : LEAP, 0);
            if (i < 0) {
                printHelp();
                break;
            }
            leapRainbow = true;
            goToEntry(i, false);
            printf("Going to %s, rainbow (until N)\n", two ? "Leap2" : "Leap");
            break;
        }
        case 'O':
        case 'o': {
            if (strandCount == 0) {
                printHelp();
                break;
            }
            const char* arg = cmd + 1;
            while (*arg == ' ') {
                arg++;
            }
            if (*arg == 0) {
                setStrandTest(-1, "O");
            } else if (*arg == 'o' || *arg == 'O' || *arg == '0') {
                setStrandTest(0, "O off");
            } else {
                int n = atoi(arg);
                if (n < 1 || n > strandCount) {
                    printf("O n needs a strand number from 1 to %d\n",
                           strandCount);
                    break;
                }
                setStrandTest(n, "O n");
            }
            break;
        }
        case 0:
            break;
        default:
            if (extraCommand == nullptr || !extraCommand(cmd)) {
                printHelp();
            }
    }
}

void ShowDirector::nudgeBrightness(bool up) {
    int b = userBrightness > 0 ? userBrightness : ownBrightness;
    //
    // Steps of about a fifth, at least 1, so they feel even from dim to
    // bright.
    int step = b / 5 > 1 ? b / 5 : 1;
    b = up ? b + step : b - step;
    b = b < 1 ? 1 : (b > 255 ? 255 : b);
    userBrightness = (uint8_t)b;
    printf("Brightness %d of 255 (+/-, until a reboot)\n", b);
}

void ShowDirector::poll() {
    //
    // A command over WiFi (show/cmd.py), at most one a frame.
    char cmd[sizeof line];
    if (RemoteCommands::take(cmd, sizeof cmd)) {
        command(cmd);
        RemoteCommands::done();
    }
    if (servesHomeAssistant) {
        homeAssistantPoll();
    }
    while (true) {
        int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT || c < 0) {
            return;
        }
        if (playlist != nullptr && lineLen == 0 && (c == '+' || c == '=' ||
                                                     c == '-' || c == '_')) {
            //
            // + and - work at once, no Enter (= and _ too, unshifted).
            nudgeBrightness(c == '+' || c == '=');
            continue;
        }
        if (c == '\r' || c == '\n') {
            line[lineLen] = 0;
            command(line);
            lineLen = 0;
        } else if (lineLen < (int)sizeof(line) - 1 && c >= ' ' && c < 127) {
            line[lineLen++] = (char)c;
        }
    }
}

//
// Home Assistant.

// The effect list: Show, the scenes in G order, Solid color. One director per
// firmware, so one list.
static const char* haEffects[NUM_SCENES + 2];

void ShowDirector::serveHomeAssistant(const char* name) {
    if (playlist != nullptr || !HomeAssistant::enabled()) {
        return;
    }
    int n = 0;
    haEffects[n++] = "Show";
    for (int i = 0; i < NUM_SCENES; i++) {
        haEffects[n++] = kScenes[i].name;
    }
    haEffects[n++] = "Solid color";
    haEffectCount = n;
    servesHomeAssistant = true;
    HomeAssistant::setLight(name, haEffects, haEffectCount);
}

bool ShowDirector::scheduleSaysOn(int64_t frameUs) {
    return locate(frameUs, hours, false).on;
}

void ShowDirector::setHaPower(HaPower p) {
    haPower = p;
    haScheduled = scheduleSaysOn(frameTimeUs);
}

void ShowDirector::setSolid(bool on) {
    if (solid && !on) {
        restartScene = true;  // The scene starts over, fading in.
    }
    solid = on;
}

void ShowDirector::homeAssistantPoll() {
    LightAsk ask;
    if (HomeAssistant::take(ask)) {
        //
        // The effect first, then the color, then on or off: "on, effect
        // Show" outside the show hours is N (which would leave it dark) and
        // then on.
        if (ask.effect >= 0 && ask.effect < haEffectCount) {
            if (ask.effect == 0) {
                command("N");
            } else if (ask.effect == haEffectCount - 1) {
                setSolid(true);
                printf("Home Assistant: solid color\n");
            } else {
                setSolid(false);
                char g[16];
                snprintf(g, sizeof g, "G %d", (int)ask.effect);
                command(g);
            }
        }
        if (ask.hasColor) {
            solidRgb[0] = ask.r;
            solidRgb[1] = ask.g;
            solidRgb[2] = ask.b;
            setSolid(true);
            printf("Home Assistant: solid color %u,%u,%u\n", ask.r, ask.g,
                   ask.b);
        }
        if (ask.brightness > 0) {
            userBrightness = (uint8_t)ask.brightness;
            printf("Home Assistant: brightness %d of 255 (until a reboot)\n",
                   ask.brightness);
        }
        if (ask.on == 0) {
            setHaPower(HaPower::OFF);
            showLog("Home Assistant: lights off until the schedule next "
                    "turns them on");
        } else if (ask.on == 1 && (haPower == HaPower::OFF || !pos.on)) {
            //
            // On when the schedule (or an earlier off) has them dark; on when
            // they're on already is nothing to do.
            setHaPower(scheduleSaysOn(frameTimeUs) ? HaPower::NONE
                                                   : HaPower::ON);
            showLog("Home Assistant: lights on%s",
                    haPower == HaPower::ON
                        ? " until the schedule next turns them off"
                        : "");
        }
    }
    LightState st;
    st.on = pos.on;
    st.brightness = userBrightness > 0 ? userBrightness : ownBrightness;
    st.r = solidRgb[0];
    st.g = solidRgb[1];
    st.b = solidRgb[2];
    if (solid) {
        st.effect = (int16_t)(haEffectCount - 1);
    } else if (clock.getTestOffsetUs() != 0 && !reelPlaying) {
        //
        // Out of step (G and friends): the scene it's playing. In step (or
        // the reel), the show.
        st.effect = 0;
        for (int i = 0; i < NUM_SCENES; i++) {
            if (kScenes[i].id == pos.scene) {
                st.effect = (int16_t)(i + 1);
            }
        }
    } else {
        st.effect = 0;
    }
    HomeAssistant::state(st);
}

}  // namespace show
