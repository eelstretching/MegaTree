#include "ShowDirector.h"

#include <stdio.h>
#include <stdlib.h>

#include "pico/stdlib.h"
#include "ShowLog.h"
#include "ShowRemote.h"
#include "show_version.h"

namespace show {

bool ShowDirector::update(uint64_t frameUs) {
    TimeService::noteFrame();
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
    if (!clock.valid()) {
        //
        // Until we know the time, stay dark rather than guess.
        pos.on = false;
        pos.level = 0;
    }
    bool starts = pos.on && (!wasOn || pos.scene != scene ||
                             pos.sceneStartUs != sceneStartUs);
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
    printBuild();
    TimeService::printHealth();
}

void ShowDirector::printHelp() {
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
}

void ShowDirector::command(const char* cmd) {
    while (*cmd == ' ') {
        cmd++;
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
            printHelp();
    }
}

void ShowDirector::poll() {
    //
    // A command over WiFi (show/cmd.py), at most one a frame.
    char cmd[sizeof line];
    if (RemoteCommands::take(cmd, sizeof cmd)) {
        command(cmd);
        RemoteCommands::done();
    }
    while (true) {
        int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT || c < 0) {
            return;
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

}  // namespace show
