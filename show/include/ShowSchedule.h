#ifndef SHOWSCHEDULE_H
#define SHOWSCHEDULE_H

#pragma once

#include <stdint.h>

/// The Christmas show's schedule, shared by every prop.
///
/// Every prop has this same table built in and works out where the show is
/// from the time of day alone, so props change scene together without
/// talking to each other. All a prop needs is a clock that agrees with the
/// others (see ShowClock), and a reboot mid-show just jumps back in at the
/// right place.
///
/// The show is a loop of scenes that starts again every kLoopSeconds,
/// counting from lights on (4:30 pm) each day, so the show opens with Hearth
/// every night whatever the loop's length (it needn't divide a day). With a
/// 24 minute loop Hearth starts at 4:30, 4:54, 5:18... Each prop says which
/// of its own effects plays in each scene. Every scene fades in from black and back out to black
/// over kFadeUs, which hides small differences between the props' clocks.
///
/// Nothing in here touches the hardware, so it can be tested on a computer
/// (show/test).
namespace show {

/// @brief The scenes, in the order they play.
enum SceneId : uint8_t {
    HEARTH,
    CLASSIC,
    SWIRL,
    ICICLES,
    LEAP,
    LEAP2,
    CANDY_CANE,
    GREETINGS,
    CITGO,
    NUM_SCENES,
};

struct Scene {
    SceneId id;
    const char* name;
    uint32_t seconds;
};

/// @brief The scenes and how long each runs, in playing order.
constexpr Scene kScenes[NUM_SCENES] = {
    {HEARTH, "Hearth", 6 * 60},
    {CLASSIC, "Classic", 3 * 60},
    {SWIRL, "Swirl", 4 * 60},
    {ICICLES, "Icicles", 3 * 60},
    {LEAP, "Leap", 2 * 30},
    {LEAP2, "Leap2", 2 * 30},
    {CANDY_CANE, "Candy cane", 2 * 60},
    {GREETINGS, "Greetings", 2 * 60},
    {CITGO, "Citgo", 2 * 60},
};

constexpr uint32_t loopSeconds() {
    uint32_t s = 0;
    for (const Scene& sc : kScenes) {
        s += sc.seconds;
    }
    return s;
}

/// @brief How long one time round the scenes takes.
constexpr uint32_t kLoopSeconds = loopSeconds();

static_assert(kLoopSeconds > 0 && kLoopSeconds <= 86400,
              "The loop has to be between a second and a day long");

/// @brief How long each fade (in from black at the start of a scene, out to
/// black at its end) takes.
constexpr int64_t kFadeUs = 750000;

constexpr int64_t kUsPerSecond = 1000000;
constexpr int64_t kUsPerDay = 86400 * kUsPerSecond;

/// @brief When the show runs, in local time.
struct ShowHours {
    /// @brief Local time is UTC plus this. US Eastern standard time; Eastern
    /// stays on standard time from 2 Nov 2026 to 14 Mar 2027, so the whole
    /// season needs no daylight saving.
    int32_t utcOffsetMinutes = -5 * 60;
    /// @brief Lights on, in minutes after local midnight (4:30 pm).
    int32_t startMinute = 16 * 60 + 30;
    /// @brief Lights off, in minutes after local midnight (11 pm). If it's
    /// earlier than startMinute, the show runs past midnight.
    int32_t endMinute = 23 * 60;
};

/// @brief Where the show is at some moment.
struct Position {
    /// @brief Whether the show is running (inside show hours).
    bool on;
    /// @brief The scene playing (or that would be playing, if the show's
    /// off).
    SceneId scene;
    /// @brief When this scene started, in microseconds since 1970 (UTC). The
    /// same on every prop, so effects that go by the clock line up.
    int64_t sceneStartUs;
    /// @brief How far into the scene we are.
    int64_t usIntoScene;
    /// @brief How bright to be, out of 255, for the fades: 0 at the very
    /// start and end of each scene and outside show hours.
    uint8_t level;
    /// @brief In the showcase reel, what else this scene does (ReelFlag);
    /// 0 in the normal show.
    uint8_t reelFlags = 0;
    /// @brief How long this scene runs, in seconds.
    uint32_t seconds = 0;
    /// @brief Which time round the loop this is tonight, 0 for the first
    /// (from lights on). 0 in the reel.
    int32_t loop = 0;
};

/// @brief Whether the Citgo scene shows Santa's face in place of the Citgo
/// sign on the MegaTree, this time round the loop: they take turns, Santa
/// first (4:30 pm), then Citgo, then Santa... The other props show the same
/// in Citgo's place either way.
constexpr bool santaFaceLoop(int32_t loop) { return loop % 2 == 0; }

/// @brief Now and then, the MegaTree plays Snake or Tetris (playing itself)
/// in place of Candy cane: about one Candy cane in 3, which game at random.
/// The pick comes from when the scene started, so it's the same after a
/// reboot (and on every prop, though only the tree shows it).
/// @param sceneStartUs when Candy cane started (Position.sceneStartUs)
/// @return 0 for plain Candy cane, 1 for Snake, 2 for Tetris
constexpr int arcadeGame(int64_t sceneStartUs) {
    uint32_t h = (uint32_t)(sceneStartUs / 1000000) * 2654435761u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    if (h % 3 != 0) {
        return 0;
    }
    return 1 + (int)((h >> 8) % 2);
}

/// @brief The showcase reel: every scene, short, one after another, for
/// filming the whole display in one go. Started on every prop at once with
/// show/reel.py (or V on one prop's serial), it plays from a start time that
/// every prop is given, round and round, ignoring the show hours, with a
/// moment of black between one time round and the next (a place to start
/// and stop recording).
enum ReelFlag : uint8_t {
    /// @brief Santa flies across a few seconds into the scene (Hearth).
    REEL_SANTA = 1,
    /// @brief The menorah, with tonight's candles (all 8 if it isn't
    /// Hanukkah), in place of the scene (Greetings). Without it, Greetings
    /// shows the greetings even during Hanukkah.
    REEL_MENORAH = 2,
    /// @brief Santa's face in place of the Citgo sign (Citgo). Without it,
    /// Citgo shows the sign.
    REEL_SANTA_FACE = 4,
    /// @brief Snake playing itself in place of the scene (Candy cane), on
    /// a tree with the games. Only in a playlist (the office tree's).
    REEL_SNAKE = 8,
    /// @brief Tetris playing itself in place of the scene (Candy cane).
    REEL_TETRIS = 16,
    /// @brief The Leap scenes in rainbow colors (as W does). Only in a
    /// playlist.
    REEL_RAINBOW = 32,
    /// @brief The prop's alternate animation for the scene, in place of its
    /// usual one (ShowTreeAnimator::setAlternate). Only in a playlist.
    REEL_ALT = 64,
};

struct ReelScene {
    SceneId id;
    uint32_t seconds;
    uint8_t flags;
};

/// @brief The reel, in playing order. Hearth is long enough for Santa's 24 s
/// flight; Greetings for MERRY CHRISTMAS to scroll in; the menorah for all 8
/// candles to light (one every 1.5 s) and glow a while; Citgo for the neon
/// to light up, hold and go dark once (13 s) and start again; Santa's face
/// for a wink (6 s in).
constexpr ReelScene kReel[] = {
    {HEARTH, 30, REEL_SANTA},
    {CLASSIC, 12, 0},
    {SWIRL, 15, 0},
    {ICICLES, 12, 0},
    {LEAP, 15, 0},
    {LEAP2, 15, 0},
    {CANDY_CANE, 12, 0},
    {GREETINGS, 20, 0},
    {GREETINGS, 18, REEL_MENORAH},
    {CITGO, 20, 0},
    {CITGO, 15, REEL_SANTA_FACE},
};
constexpr int kReelScenes = sizeof(kReel) / sizeof(kReel[0]);

/// @brief Seconds of black after the last scene, before the reel goes round
/// again.
constexpr uint32_t kReelGapSeconds = 3;

/// @brief How far into Hearth Santa takes off in the reel.
constexpr int64_t kReelSantaUs = 3000000;

constexpr uint32_t reelSeconds() {
    uint32_t s = kReelGapSeconds;
    for (const ReelScene& sc : kReel) {
        s += sc.seconds;
    }
    return s;
}

/// @brief How long one time round the reel takes, including the black.
constexpr uint32_t kReelSeconds = reelSeconds();

/// @brief The reel switches itself off after this long, so a forgotten one
/// doesn't take over the show.
constexpr int64_t kReelMaxUs = 30ll * 60 * 1000000;

/// @brief Floor division and modulo for negative times.
constexpr int64_t floorMod(int64_t a, int64_t m) {
    int64_t r = a % m;
    return r < 0 ? r + m : r;
}

/// @brief Works out where the show is.
/// @param unixUs the time, in microseconds since 1970 (UTC)
/// @param hours when the show runs
/// @param alwaysOn if true, ignore the show hours and run all day (for
/// testing in the daytime)
Position locate(int64_t unixUs, const ShowHours& hours = ShowHours(),
                bool alwaysOn = false);

/// @brief Works out where the showcase reel is.
/// @param unixUs the time, in microseconds since 1970 (UTC)
/// @param startUs when the reel started (the same on every prop)
/// @return on is false before startUs and in the black between times round
Position locateReel(int64_t unixUs, int64_t startUs);

/// @brief Works out where a playlist is: the reel's scheme with any list of
/// scenes, round and round from startUs, each scene fading in and out, with
/// gapSeconds of black after the last one. locateReel() is this with kReel.
/// The office tree plays its own list this way, from power on.
/// @param unixUs the time, in microseconds since 1970 (UTC), or any other
/// clock as long as startUs is on the same one
/// @param startUs when the list started
/// @param index set to which entry of the list is playing (or the last, in
/// the black), if not null
Position locatePlaylist(int64_t unixUs, int64_t startUs, const ReelScene* list,
                        int n, uint32_t gapSeconds, int* index = nullptr);

/// @brief How long one time round a playlist takes, including the black.
uint32_t playlistSeconds(const ReelScene* list, int n, uint32_t gapSeconds);

/// @brief Which time round the reel this is (1 for the first), or 0 before
/// it starts. For the status line.
int reelRound(int64_t unixUs, int64_t startUs);

/// @brief Breaks a time into a local date and time of day, for printing.
void localTime(int64_t unixUs, int32_t utcOffsetMinutes, int& year,
               int& month, int& day, int& hour, int& minute, int& second);

/// @brief The first night of Hanukkah 2026, as a local date: the first
/// candle is lit at sundown on Friday 4 December (25 Kislev 5787 begins), and
/// the eighth on Friday 11 December. The show runs in the evening, after
/// sundown, so the date of the show is the date the candles are lit.
constexpr int kHanukkahYear = 2026;
constexpr int kHanukkahMonth = 12;
constexpr int kHanukkahDay = 4;

/// @brief Which night of Hanukkah it is on the local date of a time.
/// @return 1 to 8 (the number of candles to light, not counting the
/// shamash), or 0 if it isn't Hanukkah
int hanukkahNight(int64_t unixUs, int32_t utcOffsetMinutes);

/// @brief New Year's Eve: the show stays on past its usual lights off, until
/// this long after midnight, for the MegaTree's countdown and fireworks
/// (NewYearScene.h). The other props play the loop as usual until then.
constexpr int64_t kNewYearCelebrateSeconds = 15 * 60;

/// @brief If a time is on New Year's Eve (local date 31 December) or New
/// Year's Day, the moment the year turns (local midnight between the two), in
/// microseconds since 1970 (UTC); 0 on any other day.
int64_t newYearMidnightUs(int64_t unixUs, int32_t utcOffsetMinutes);

/// @brief The next local midnight on 1 January after a time, in microseconds
/// since 1970 (UTC). For the Y command's dry run.
int64_t nextNewYearUs(int64_t unixUs, int32_t utcOffsetMinutes);

/// @brief Lights on and lights off on New Year's Eve, given the midnight
/// (newYearMidnightUs): lights on at the usual time on the 31st, lights off
/// kNewYearCelebrateSeconds after midnight.
int64_t newYearLightsOnUs(int64_t midnightUs, const ShowHours& hours);
int64_t newYearLightsOffUs(int64_t midnightUs);

/// @brief A fade level for a point that's us microseconds from the nearest
/// cut to black: 0 there, up to 255 after kFadeUs.
uint8_t fadeLevel(int64_t us);

/// @brief Seconds since 1970 for a UTC date and time.
int64_t toUnixSeconds(int year, int month, int day, int hour, int minute,
                      int second);

}  // namespace show

#endif
