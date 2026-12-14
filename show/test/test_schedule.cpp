// Checks the show schedule on a computer. Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -Ishow/include show/src/ShowSchedule.cpp
//       show/test/test_schedule.cpp -o /tmp/test_schedule
//   /tmp/test_schedule
//
#include <stdio.h>
#include <stdlib.h>

#include "ShowSchedule.h"

using namespace show;

static int failures = 0;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                              \
        }                                                            \
    } while (0)

/// @brief Microseconds since 1970 for a local (US Eastern standard) time.
static int64_t eastern(int y, int mo, int d, int h, int mi, int s,
                       int64_t us = 0) {
    return (toUnixSeconds(y, mo, d, h, mi, s) + 5 * 3600) * kUsPerSecond + us;
}

int main() {
    CHECK(kLoopSeconds == 24 * 60);

    // Round trip through the date helpers.
    {
        int y, mo, d, h, mi, s;
        localTime(eastern(2026, 12, 24, 19, 41, 7), -300, y, mo, d, h, mi, s);
        CHECK(y == 2026 && mo == 12 && d == 24 && h == 19 && mi == 41 &&
              s == 7);
        CHECK(toUnixSeconds(1970, 1, 1, 0, 0, 0) == 0);
        CHECK(toUnixSeconds(2026, 11, 12, 0, 0, 0) == 1794441600);
    }

    // Dark before 4:30 pm, and at 11 pm.
    CHECK(!locate(eastern(2026, 12, 1, 16, 29, 59)).on);
    CHECK(locate(eastern(2026, 12, 1, 16, 29, 59)).level == 0);
    CHECK(locate(eastern(2026, 12, 1, 22, 30, 0)).on);
    CHECK(!locate(eastern(2026, 12, 1, 23, 0, 0)).on);
    CHECK(!locate(eastern(2026, 12, 1, 3, 0, 0)).on);

    // The show opens at 4:30 pm with the start of a loop, Hearth, fading in
    // from black.
    {
        Position p = locate(eastern(2026, 12, 1, 16, 30, 0));
        CHECK(p.on);
        CHECK(p.scene == HEARTH);
        CHECK(p.usIntoScene == 0);
        CHECK(p.level == 0);
        p = locate(eastern(2026, 12, 1, 16, 30, 0, kFadeUs / 2));
        CHECK(p.level > 100 && p.level < 160);
        p = locate(eastern(2026, 12, 1, 16, 30, 1));
        CHECK(p.level == 255);
    }

    // And it opens with Hearth every night of the season, whatever the
    // loop's length: the loops start over at lights on each day.
    for (int day = 0; day < 45; day++) {
        int mo = day < 30 ? 11 : 12;
        int d = day < 30 ? day + 1 : day - 29;
        Position p = locate(eastern(2026, mo, d, 16, 30, 0));
        CHECK(p.on);
        CHECK(p.scene == HEARTH);
        CHECK(p.usIntoScene == 0);
    }

    // The scenes in order through a loop: loops start every 24 minutes from
    // 4:30, so one starts at 7:18 pm. Minutes here are past 7:18.
    {
        struct {
            int minute;
            int second;
            SceneId scene;
        } expect[] = {
            {0, 1, HEARTH},      {5, 59, HEARTH},      {6, 0, CLASSIC},
            {8, 59, CLASSIC},    {9, 0, SWIRL},        {12, 59, SWIRL},
            {13, 0, ICICLES},    {16, 0, LEAP},        {16, 59, LEAP},
            {17, 0, LEAP2},      {17, 59, LEAP2},      {18, 0, CANDY_CANE},
            {19, 59, CANDY_CANE}, {20, 0, GREETINGS},  {21, 59, GREETINGS},
            {22, 0, CITGO},      {23, 59, CITGO},
            {24, 0, HEARTH},     {48, 30, HEARTH},     {64, 30, LEAP},
        };
        for (auto& e : expect) {
            Position p = locate(eastern(2026, 12, 1, 19, 18 + e.minute, 0) +
                                e.second * kUsPerSecond);
            CHECK(p.on);
            CHECK(p.scene == e.scene);
        }
    }

    // Santa's face and the Citgo sign take turns in Citgo's slot, Santa
    // first: loop 0 starts at 4:30, loop 1 at 4:54, ... and the loop number
    // goes on counting past midnight.
    {
        Position p = locate(eastern(2026, 12, 1, 16, 52, 30));
        CHECK(p.on && p.scene == CITGO && p.loop == 0 && santaFaceLoop(p.loop));
        p = locate(eastern(2026, 12, 1, 17, 16, 30));
        CHECK(p.on && p.scene == CITGO && p.loop == 1 && !santaFaceLoop(p.loop));
        p = locate(eastern(2026, 12, 1, 17, 40, 30));
        CHECK(p.scene == CITGO && p.loop == 2 && santaFaceLoop(p.loop));
        // 7:18 pm starts loop 7.
        p = locate(eastern(2026, 12, 1, 19, 40, 30));
        CHECK(p.scene == CITGO && p.loop == 7 && !santaFaceLoop(p.loop));
        p = locate(eastern(2026, 12, 1, 19, 18, 1));
        CHECK(p.scene == HEARTH && p.loop == 7);
        // The next day starts at loop 0 again.
        p = locate(eastern(2026, 12, 2, 16, 30, 5));
        CHECK(p.scene == HEARTH && p.loop == 0);
    }

    // Every prop gets the same scene start, wherever it is in the scene.
    {
        int64_t start = eastern(2026, 12, 1, 19, 35, 0);  // Leap
        CHECK(locate(start).sceneStartUs == start);
        CHECK(locate(start + 12345678).sceneStartUs == start);
        CHECK(locate(start + 59 * kUsPerSecond).sceneStartUs == start);
        CHECK(locate(start + 12345678).usIntoScene == 12345678);
    }

    // Fade out at the end of a scene, all the way to black at the cut.
    {
        int64_t cut = eastern(2026, 12, 1, 19, 24, 0);  // Hearth to Classic
        CHECK(locate(cut - 1).level == 0);
        CHECK(locate(cut - kFadeUs / 2).level > 100);
        CHECK(locate(cut - kFadeUs - 1).level == 255);
        CHECK(locate(cut).level == 0);
    }

    // Lights off at 11 is 6 minutes into a loop, at the end of Hearth, and
    // fades out.
    {
        Position p = locate(eastern(2026, 12, 1, 22, 59, 59, 900000));
        CHECK(p.on);
        CHECK(p.scene == HEARTH);
        CHECK(p.level < 50);
    }

    // Show hours that aren't on a scene boundary still fade.
    {
        ShowHours h;
        h.startMinute = 17 * 60 + 3;  // 5:03 pm: loops start there instead
        Position p = locate(eastern(2026, 12, 1, 17, 3, 0, 100000), h);
        CHECK(p.on);
        CHECK(p.scene == HEARTH);
        CHECK(p.level < 50);
        CHECK(locate(eastern(2026, 12, 1, 17, 3, 1), h).level == 255);
    }

    // Shows that run past midnight.
    {
        ShowHours h;
        h.startMinute = 22 * 60;
        h.endMinute = 1 * 60;
        CHECK(locate(eastern(2026, 12, 31, 23, 30, 0), h).on);
        CHECK(locate(eastern(2027, 1, 1, 0, 30, 0), h).on);
        CHECK(!locate(eastern(2027, 1, 1, 1, 0, 0), h).on);
    }

    // Always on runs in the daytime.
    {
        // 10:54 am is 14 loops before 4:30 pm.
        Position p = locate(eastern(2026, 12, 1, 10, 54, 30), ShowHours(), true);
        CHECK(p.on);
        CHECK(p.scene == HEARTH);
        CHECK(p.level == 255);
    }

    // Hanukkah 2026: the first candle on the evening of Friday 4 December,
    // the eighth on Friday 11 December, by the local date.
    CHECK(hanukkahNight(eastern(2026, 12, 3, 22, 59, 59), -300) == 0);
    CHECK(hanukkahNight(eastern(2026, 12, 4, 16, 30, 0), -300) == 1);
    CHECK(hanukkahNight(eastern(2026, 12, 4, 23, 59, 59), -300) == 1);
    CHECK(hanukkahNight(eastern(2026, 12, 5, 0, 0, 0), -300) == 2);
    CHECK(hanukkahNight(eastern(2026, 12, 7, 18, 0, 0), -300) == 4);
    CHECK(hanukkahNight(eastern(2026, 12, 11, 22, 0, 0), -300) == 8);
    CHECK(hanukkahNight(eastern(2026, 12, 12, 17, 0, 0), -300) == 0);
    CHECK(hanukkahNight(eastern(2026, 12, 25, 17, 0, 0), -300) == 0);

    // The showcase reel.
    {
        CHECK(kReelSeconds == 187);
        int64_t start = eastern(2026, 12, 2, 21, 0, 0);
        CHECK(!locateReel(start - 1, start).on);
        CHECK(reelRound(start - 1, start) == 0);
        Position p = locateReel(start, start);
        CHECK(p.on && p.scene == HEARTH && p.level == 0);
        CHECK(p.reelFlags == REEL_SANTA);
        p = locateReel(start + 10 * kUsPerSecond, start);
        CHECK(p.on && p.scene == HEARTH && p.level == 255);
        CHECK(p.sceneStartUs == start);
        // Classic from 30 s, Swirl from 42 s.
        p = locateReel(start + 30 * kUsPerSecond, start);
        CHECK(p.scene == CLASSIC && p.usIntoScene == 0 && p.reelFlags == 0);
        CHECK(p.sceneStartUs == start + 30 * kUsPerSecond);
        CHECK(locateReel(start + 42 * kUsPerSecond, start).scene == SWIRL);
        // Greetings 111-131 s, then the menorah 131-149 s, then black.
        p = locateReel(start + 120 * kUsPerSecond, start);
        CHECK(p.scene == GREETINGS && p.reelFlags == 0);
        p = locateReel(start + 140 * kUsPerSecond, start);
        CHECK(p.scene == GREETINGS && p.reelFlags == REEL_MENORAH);
        CHECK(p.sceneStartUs == start + 131 * kUsPerSecond);
        // Citgo 149-169 s, Santa's face 169-184 s, then black.
        p = locateReel(start + 150 * kUsPerSecond, start);
        CHECK(p.on && p.scene == CITGO && p.reelFlags == 0);
        CHECK(p.sceneStartUs == start + 149 * kUsPerSecond);
        p = locateReel(start + 170 * kUsPerSecond, start);
        CHECK(p.on && p.scene == CITGO && p.reelFlags == REEL_SANTA_FACE);
        CHECK(p.sceneStartUs == start + 169 * kUsPerSecond);
        CHECK(!locateReel(start + 185 * kUsPerSecond, start).on);
        // Round again.
        p = locateReel(start + 187 * kUsPerSecond + 5, start);
        CHECK(p.on && p.scene == HEARTH);
        CHECK(p.sceneStartUs == start + 187 * kUsPerSecond);
        CHECK(reelRound(start + 187 * kUsPerSecond, start) == 2);
    }

    {
        // Snake or Tetris in place of Candy cane: about one in 3 over a
        // season's nights, both games, every scene the same each time asked.
        int picks[3] = {};
        int64_t first = eastern(2026, 12, 1, 16, 30, 0);
        for (int night = 0; night < 31; night++) {
            for (int64_t t = first + night * kUsPerDay;
                 t < first + night * kUsPerDay + 6 * 3600 * kUsPerSecond;
                 t += (int64_t)kLoopSeconds * kUsPerSecond) {
                Position p = locate(t + 18 * 60 * kUsPerSecond + 30 * kUsPerSecond);
                CHECK(p.scene == CANDY_CANE);
                int g = arcadeGame(p.sceneStartUs);
                CHECK(g >= 0 && g <= 2);
                CHECK(g == arcadeGame(p.sceneStartUs));
                picks[g]++;
            }
        }
        int all = picks[0] + picks[1] + picks[2];
        CHECK(picks[1] > all / 8 && picks[2] > all / 8);
        CHECK(picks[0] > all / 2 && picks[0] < all * 4 / 5);
    }

    {
        // A playlist (the office tree's): no gap, round and round from its
        // start, each entry fading in and out, its flags carried through.
        static const ReelScene list[] = {
            {HEARTH, 45, 0},
            {CANDY_CANE, 30, REEL_SNAKE},
            {CANDY_CANE, 30, 0},
        };
        int64_t start = 5 * kUsPerSecond;
        CHECK(playlistSeconds(list, 3, 0) == 105);
        int i = -1;
        Position p = locatePlaylist(start, start, list, 3, 0, &i);
        CHECK(p.on && p.scene == HEARTH && i == 0 && p.level == 0);
        p = locatePlaylist(start + 50 * kUsPerSecond, start, list, 3, 0, &i);
        CHECK(p.on && p.scene == CANDY_CANE && i == 1 &&
              p.reelFlags == REEL_SNAKE && p.level == 255);
        CHECK(p.sceneStartUs == start + 45 * kUsPerSecond);
        p = locatePlaylist(start + 80 * kUsPerSecond, start, list, 3, 0, &i);
        CHECK(p.scene == CANDY_CANE && i == 2 && p.reelFlags == 0);
        CHECK(p.sceneStartUs == start + 75 * kUsPerSecond);
        p = locatePlaylist(start + 106 * kUsPerSecond, start, list, 3, 0, &i);
        CHECK(p.on && p.scene == HEARTH && i == 0);
        CHECK(p.sceneStartUs == start + 105 * kUsPerSecond);
        CHECK(!locatePlaylist(start - 1, start, list, 3, 0, &i).on);
    }

    // New Year's Eve: on from the usual 4:30 pm until 12:15 am, with no
    // fade at the usual 11 pm lights off; 1 Jan's evening is ordinary.
    {
        int64_t midnight = eastern(2027, 1, 1, 0, 0, 0);
        CHECK(newYearMidnightUs(eastern(2026, 12, 31, 10, 0, 0), -300) ==
              midnight);
        CHECK(newYearMidnightUs(eastern(2027, 1, 1, 0, 5, 0), -300) ==
              midnight);
        CHECK(newYearMidnightUs(eastern(2026, 12, 30, 23, 0, 0), -300) == 0);
        CHECK(newYearMidnightUs(eastern(2027, 1, 2, 0, 5, 0), -300) == 0);
        CHECK(nextNewYearUs(eastern(2026, 12, 25, 12, 0, 0), -300) ==
              midnight);
        CHECK(newYearLightsOnUs(midnight, ShowHours()) ==
              eastern(2026, 12, 31, 16, 30, 0));
        CHECK(newYearLightsOffUs(midnight) == eastern(2027, 1, 1, 0, 15, 0));

        CHECK(!locate(eastern(2026, 12, 31, 16, 29, 0)).on);
        CHECK(locate(eastern(2026, 12, 31, 16, 45, 0)).on);
        Position p = locate(eastern(2026, 12, 31, 23, 0, 0));
        CHECK(p.on);
        // Mid-scene at 11 pm on New Year's Eve: no lights-off fade.
        CHECK(p.usIntoScene < kFadeUs || p.level == 255 ||
              (int64_t)p.seconds * kUsPerSecond - p.usIntoScene < kFadeUs);
        CHECK(locate(eastern(2026, 12, 31, 23, 59, 59)).on);
        CHECK(locate(eastern(2027, 1, 1, 0, 0, 0)).on);
        CHECK(locate(eastern(2027, 1, 1, 0, 14, 59)).on);
        CHECK(locate(eastern(2027, 1, 1, 0, 14, 59, 900000)).level < 255);
        CHECK(!locate(eastern(2027, 1, 1, 0, 15, 0)).on);
        CHECK(!locate(eastern(2027, 1, 1, 12, 0, 0)).on);
        CHECK(locate(eastern(2027, 1, 1, 18, 0, 0)).on);
        CHECK(!locate(eastern(2027, 1, 1, 23, 30, 0)).on);
        // An ordinary night still goes off at 11.
        CHECK(!locate(eastern(2026, 12, 30, 23, 30, 0)).on);
    }

    if (failures == 0) {
        printf("All schedule tests passed\n");
        return 0;
    }
    printf("%d failures\n", failures);
    return 1;
}
