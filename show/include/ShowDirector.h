#ifndef SHOWDIRECTOR_H
#define SHOWDIRECTOR_H

#pragma once

#include <stdint.h>

#include "ShowSchedule.h"
#include "ShowTime.h"
#include "pico/time.h"

/// Core 0's side of the show: knows the show time (through a ShowClock),
/// works out the scene and fade level each frame, and takes commands over
/// serial for testing. The show animators (ShowTreeAnimator,
/// ShowArchAnimator) ask it what to draw.
///
/// Commands, one per line, over USB serial (or the UART):
///
///   S     Print the status.
///   A     Run all the time, ignoring the show hours (for daytime testing).
///   G n   Go to scene n (1-6) now and run all the time. This puts this prop
///         out of step with the others until N.
///   N     Back to normal: show hours, and in step with the other props.
///   T     Ask an internet time server for the time now.
///   M [n] (Props with a menorah: the MegaTree.) Show the menorah now, with
///         n candles (1-8), or tonight's if it's Hanukkah, or all 8 if not.
///         Until N, every Hanukkah scene lights n candles.
///   F     (Props with Santa: the MegaTree.) Santa and his reindeer fly
///         across now, in Santa's scene (out of step until N).
///   C     Go to the Citgo scene now, like G with its number, with the
///         Citgo sign on the MegaTree (until N).
///   H     Go to the Citgo scene now with Santa's face on the MegaTree in
///         place of the sign (until N). The two take turns in the show.
///   P [n] (The MegaTree.) Go to Candy cane now with Snake (P 1) or Tetris
///         (P 2) playing itself on the tree in its place, or whichever's
///         next if n is left out (until N). The tree does that about one
///         Candy cane in 3 anyway (arcadeGame).
///   W [2] Go to Leap (or Leap2) now, in rainbow colors (see LeapColors),
///         out of step until N.
///   V     The showcase reel (kReel) on this prop alone, from the next whole
///         minute. show/reel.py starts it on every prop at once, over WiFi.
///         N stops it; it stops itself after 30 minutes.
///   R n   (Props with a ruler: the MegaTree.) Light the bottom n pixels of
///         every strand, in blocks of 5, to count how many lie on the
///         ground. R or R 0 stops it; it stops itself after 20 minutes.
///
/// A prop given a playlist (setPlaylist(), the office tree) has no show
/// hours and no wall clock: it plays its list from power on, round and
/// round, on the board's own timer. Its commands are its own (printHelp()):
/// J skips to the next scene, G n holds scene n, N goes back to the list,
/// B n sets the brightness, and F, H, P, W and O as above.
///         show/ruler.py does the same over WiFi.
///   O     (Props with a ruler.) Strand colors: every strand lit red, green,
///         blue, red, ... from the left, so a strand showing its neighbor's
///         colors (a duplicate) breaks the pattern; the first strand of each
///         8 (each output board) has a white band halfway up. Prints which
///         strand is which color.
///   O n   Strand n (from 1) alone, white, everything else dark.
///   O off Back to the show. N stops it too; it stops itself after 20
///         minutes.
///   Y [n] New Year's Eve dry run: move this prop's clock to n seconds (60
///         if left out) before midnight on the coming New Year's Eve, so the
///         MegaTree's countdown, final ten and fireworks play now. Out of
///         step until N, and it goes back by itself once that pretend New
///         Year's show is over (a quarter past midnight). show/cmd.py
///         newyear sends it to every prop at once.
namespace show {

class ShowDirector {
   protected:
    ShowClock clock;
    ShowHours hours;
    bool alwaysOn = false;
    Position pos = {};
    int scene = -1;
    int64_t sceneStartUs = 0;
    bool wasOn = false;
    uint64_t lastStatusUs = 0;

    bool hasMenorah = false;
    int nightOverride = 0;

    // Santa's face in Citgo's place: 1 forced (H), -1 forced off (C), 0
    // taking turns with the sign as the schedule says.
    bool hasSantaFace = false;
    int santaFaceOverride = 0;

    // Snake or Tetris in Candy cane's place: 0 as the schedule says
    // (arcadeGame), -1 forced off (G), 1 Snake, 2 Tetris (P).
    bool hasArcade = false;
    int arcadeOverride = 0;
    int lastArcade = 2;

    bool hasSanta = false;
    SceneId santaScene = HEARTH;
    int64_t santaFirstUs = -1;
    int64_t santaEveryUs = 0;
    int64_t santaFlightUs = 0;
    bool santaAsked = false;

    // The showcase reel: on, when it starts (show time, UTC), and when it
    // switches itself off.
    bool reel = false;
    int64_t reelStartUs = 0;
    int64_t reelEndUs = 0;
    // This frame's position came from the reel (it has started).
    bool reelPlaying = false;

    // The ruler: how many pixels it lights (0 for off), and when it switches
    // itself off (on this board's own clock, time_us_64()).
    bool leapRainbow = false;
    bool hasRuler = false;
    int rulerPx = 0;
    uint64_t rulerEndUs = 0;
    void setRuler(int pixels, const char* from);

    // The strand colors (O): 0 for off, -1 for every strand red, green,
    // blue, ..., or a strand number (from 1) to light that strand alone. When
    // it switches itself off, on time_us_64().
    int strandCount = 0;
    int rowsPerStrand = 1;
    int strandTest = 0;
    bool topperStrand = false;
    uint64_t strandTestEndUs = 0;
    void setStrandTest(int mode, const char* from);
    void printStrandColors();

    void startReel(int64_t startUs, const char* from);
    void stopReel(const char* why);
    void printLocal(int64_t unixUs);
    void formatLocal(int64_t unixUs, char* buf, int size);

    // New Year's Eve: whether this prop has the countdown (the MegaTree),
    // and how long it takes; the latest frame's time; and a Y dry run's
    // pretend midnight (0 for none).
    bool hasNewYear = false;
    int64_t newYearCountdownUs = 0;
    int64_t frameTimeUs = 0;
    int64_t dryRunMidnightUs = 0;

    // The animator's frame counters (setFrameCounters), and the missed
    // count over the last full minute, sampled in update().
    const uint* missedFrames = nullptr;
    const uint* shownFrames = nullptr;
    uint64_t missedWindowUs = 0;
    uint missedWindowBase = 0;
    int missedLastMinute = -1;
    void sampleMissedFrames();
    void printFrames();

    char line[32];
    int lineLen = 0;

    // serveWebPage served a page (for the help).
    bool servesWebPage = false;

    // Home Assistant (serveHomeAssistant): whether it's on, the effect list
    // (Show, the scenes in G order, Solid color), and what it has asked for.
    // Its on or off holds until the schedule next changes (as the house
    // string's X and W do), so a light left off in Home Assistant still comes
    // on at the next show; haScheduled is what the schedule said when it
    // was set. Solid color holds until another effect, or N.
    enum class HaPower : uint8_t { NONE, ON, OFF };
    bool servesHomeAssistant = false;
    // (The effect list itself is a static in ShowDirector.cpp, off core 0's
    // stack, where the director lives in main().)
    int haEffectCount = 0;
    HaPower haPower = HaPower::NONE;
    bool haScheduled = false;
    bool solid = false;
    uint8_t solidRgb[3] = {255, 150, 60};
    // Start the scene over next frame (solid color has ended).
    bool restartScene = false;
    /// @brief Whether the schedule alone (show hours, no A or G) says on.
    bool scheduleSaysOn(int64_t frameUs);
    void setHaPower(HaPower p);
    void setSolid(bool on);
    /// @brief Takes Home Assistant's asks and tells it how things are, once
    /// a frame.
    void homeAssistantPoll();

    // The playlist (setPlaylist): the list, when it started on this board's
    // own timer, which entry is playing, and the entry held by G (-1 for
    // none) since when.
    const ReelScene* playlist = nullptr;
    const char* altNames[NUM_SCENES] = {};
    int playlistLen = 0;
    int64_t playBaseUs = 0;
    int64_t playStartUs = 0;
    int playIndex = 0;
    int pinned = -1;
    int64_t pinnedAtUs = 0;
    // The brightness B set, or 0 for the prop's own.
    uint8_t userBrightness = 0;
    // The brightness the prop asked for last (faded()'s), for + and -.
    uint8_t ownBrightness = 32;
    /// @brief + and - (playlist only): a step brighter or dimmer.
    void nudgeBrightness(bool up);
    bool (*extraCommand)(const char* cmd) = nullptr;
    const char* extraHelp = nullptr;

    void playlistCommand(const char* cmd);
    void printPlaylistStatus();
    void printPlaylistHelp();
    /// @brief Jumps to the start of an entry of the playlist.
    /// @param hold whether to stay on it (G) or carry on round from it
    void goToEntry(int i, bool hold);
    /// @brief The first entry of the playlist that's this scene with these
    /// flags (any of them, or none if flags is 0), or -1.
    int findEntry(SceneId id, uint8_t flags) const;

    void command(const char* cmd);

    /// @brief Shifts this prop's clock so that a scene started a moment ago,
    /// and runs all the time.
    void goToScene(SceneId id);

   public:
    ShowDirector(const ShowHours& hours = ShowHours()) : hours(hours) {}

    /// @brief The show time, in microseconds since 1970 (UTC), for the
    /// animators' clockUs().
    uint64_t clockUs() {
        if (playlist != nullptr) {
            return (uint64_t)((int64_t)time_us_64() + playBaseUs);
        }
        int64_t t = clock.nowUs();
        return t > 0 ? (uint64_t)t : 0;
    }

    /// @brief Works out where the show is for a frame. Call once a frame.
    /// @param frameUs the frame's time on clockUs()
    /// @return true if a scene starts this frame (including when the show
    /// comes on, or a prop starts up partway through a scene), meaning the
    /// animator should start that scene's effect
    bool update(uint64_t frameUs);

    const Position& position() { return pos; }

    /// @brief Whether the showcase reel is playing now.
    bool inReel() { return reelPlaying; }

    /// @brief Whether the lights should be on (showing something) at all.
    bool on() { return pos.on; }

    /// @brief A brightness scaled by the current fade level (no fades in
    /// solid color: it stays put through the scene changes underneath).
    uint8_t faded(uint8_t brightness) {
        ownBrightness = brightness;
        if (userBrightness > 0) {
            brightness = userBrightness;
        }
        if (solid && pos.on) {
            return brightness;
        }
        return (uint8_t)((uint32_t)brightness * pos.level / 255);
    }

    /// @brief Whether Home Assistant has the lights on in one solid color
    /// (its color, or the Solid color effect), and if so which. The animators
    /// fill everything with it in place of the scene.
    bool solidColor(uint8_t& r, uint8_t& g, uint8_t& b) const {
        if (!solid || !pos.on) {
            return false;
        }
        r = solidRgb[0];
        g = solidRgb[1];
        b = solidRgb[2];
        return true;
    }

    /// @brief Shows this prop in Home Assistant as a light called name
    /// ("MegaTree"), over MQTT (show/include/HomeAssistant.h): on/off
    /// (until the schedule next changes), brightness (as + and - would set
    /// it, until a reboot), a color (the whole prop in that one color), and
    /// effects: Show (back in step, N), each scene (G n) and Solid color.
    /// Show-schedule props only (not a playlist); builds with a broker only,
    /// otherwise it does nothing.
    void serveHomeAssistant(const char* name);

    /// @brief Plays a list of scenes, round and round from power on, in
    /// place of the show's schedule: no show hours, no wall clock (the time
    /// is this board's own timer, so neither a DS3231 nor WiFi is needed),
    /// and the playlist's commands (see printHelp()). For the office tree.
    /// Each entry's flags pick what plays in its scene (Santa's face, Snake,
    /// Tetris, the menorah).
    /// @param list the scenes (not copied: keep it around)
    /// @param n how many
    /// @param seed varies the picks that go by the time (Leap's colors, the
    /// games) from one power on to the next
    void setPlaylist(const ReelScene* list, int n, uint32_t seed);

    /// @brief Whether there's a playlist, and which entry of it is playing.
    bool hasPlaylist() const { return playlist != nullptr; }
    int playlistIndex() const { return playIndex; }

    /// @brief A name for a playlist entry: its scene's, or what its flags put
    /// in its place.
    const char* entryName(const ReelScene& e) const;

    /// @brief A name for a playlist entry flagged REEL_ALT (the prop's
    /// alternate animation for that scene), for the help and status.
    void setAltName(SceneId scene, const char* name) { altNames[scene] = name; }

    /// @brief Adds commands of the prop's own: any command the director
    /// doesn't know goes to it first.
    /// @param handler returns true if it took the command
    /// @param help lines for the help, or nullptr
    void setExtraCommands(bool (*handler)(const char* cmd), const char* help) {
        extraCommand = handler;
        extraHelp = help;
    }

    /// @brief Reads any serial commands waiting, without blocking. Call once
    /// a frame.
    void poll();

    void printStatus();

    /// @brief Hands the director the animator's frame counters, so the
    /// status (S, the phone page, cmd.py status) can say how many frames
    /// came late: since boot and in the last full minute.
    void setFrameCounters(const uint* missed, const uint* frames) {
        missedFrames = missed;
        shownFrames = frames;
    }

    /// @brief Whether W asked for the Leap scenes in rainbow colors (until
    /// N).
    bool rainbowLeap() const {
        return leapRainbow ||
               (playlist != nullptr && (pos.reelFlags & REEL_RAINBOW));
    }

    /// @brief Says this prop draws the ruler, which turns on the R command.
    void enableRuler() { hasRuler = true; }

    /// @brief Says how many strands this prop has, which turns on the O
    /// command (strand colors).
    void enableStrandTest(int strands) { strandCount = strands; }

    /// @brief Says this prop has a star topper, which the O command lights as
    /// one more strand after the last (strand count + 1).
    void enableTopperStrand() { topperStrand = true; }

    /// @brief The strand number the O command gives the topper, or 0 if there
    /// isn't one.
    int topperStrandNumber() { return topperStrand ? strandCount + 1 : 0; }

    /// @brief What the O command asked for: 0 for off, -1 for every strand
    /// red, green, blue, ..., or a strand number (from 1) to light alone.
    int strandColors() { return strandTest; }

    /// @brief How many pixels at the bottom of each strand the ruler lights,
    /// or 0 if it's off.
    int ruler() { return rulerPx; }

    /// @brief Says this prop has a menorah, which turns on the M command.
    void enableMenorah() { hasMenorah = true; }

    /// @brief Says this prop shows Santa's face in place of the Citgo sign
    /// every other time round, for the help.
    void enableSantaFace() { hasSantaFace = true; }

    /// @brief Whether the scene now is Citgo with Santa's face in place of
    /// the sign: every other time round the loop (santaFaceLoop), or as H
    /// or C said, or in the reel the scene marked REEL_SANTA_FACE.
    bool santaFace() const {
        if (pos.scene != CITGO) {
            return false;
        }
        if (reelPlaying || playlist != nullptr) {
            return (pos.reelFlags & REEL_SANTA_FACE) != 0;
        }
        if (santaFaceOverride != 0) {
            return santaFaceOverride > 0;
        }
        return santaFaceLoop(pos.loop);
    }

    /// @brief Says this prop plays Snake and Tetris now and then in place of
    /// Candy cane, which turns on the P command's help.
    void enableArcade() { hasArcade = true; }

    /// @brief Whether the scene now is Candy cane with a game in its place
    /// on the MegaTree, and which: about one Candy cane in 3 (arcadeGame),
    /// or as P said. Never in the reel.
    /// @return 0 for none, 1 for Snake, 2 for Tetris
    int arcadeGame() const {
        if (playlist != nullptr) {
            return (pos.reelFlags & REEL_SNAKE)    ? 1
                   : (pos.reelFlags & REEL_TETRIS) ? 2
                                                   : 0;
        }
        if (pos.scene != CANDY_CANE || reelPlaying) {
            return 0;
        }
        if (arcadeOverride != 0) {
            return arcadeOverride > 0 ? arcadeOverride : 0;
        }
        return show::arcadeGame(pos.sceneStartUs);
    }

    /// @brief Says this prop has Santa flying over a scene, which turns on
    /// the F command. The times are for the help: when the first flight
    /// starts into the scene (or -1 for only on F), how often after that (0
    /// for once), and how long one takes.
    void enableSanta(SceneId scene, int64_t firstUs, int64_t everyUs,
                     int64_t flightUs) {
        hasSanta = true;
        santaScene = scene;
        santaFirstUs = firstUs;
        santaEveryUs = everyUs;
        santaFlightUs = flightUs;
    }

    /// @brief Whether F asked for a flight since the last call.
    bool takeSantaRequest() {
        bool asked = santaAsked;
        santaAsked = false;
        return asked;
    }

    /// @brief Which night of Hanukkah it is (the number of candles to light),
    /// or 0 if it isn't Hanukkah. M n overrides it, for testing.
    int hanukkahNight() {
        return nightOverride > 0
                   ? nightOverride
                   : show::hanukkahNight(clock.nowUs(), hours.utcOffsetMinutes);
    }

    /// @brief Whether the scene now is Hanukkah's: Greetings on the nights
    /// of Hanukkah (or with M), where the tree shows the menorah and the
    /// arches and star go blue and white. In the reel, only the menorah's
    /// Greetings.
    /// @return how many candles to light (1-8), or 0 if it isn't
    int menorahNight() {
        if (pos.scene != GREETINGS) {
            return 0;
        }
        if (playlist != nullptr) {
            return (pos.reelFlags & REEL_MENORAH)
                       ? (nightOverride > 0 ? nightOverride : 8)
                       : 0;
        }
        int night = hanukkahNight();
        if (reelPlaying) {
            return (pos.reelFlags & REEL_MENORAH) ? (night > 0 ? night : 8) : 0;
        }
        return night;
    }

    /// @brief Says this prop plays the New Year's Eve countdown (the
    /// MegaTree), which takes countdownUs before midnight.
    void enableNewYear(int64_t countdownUs) {
        hasNewYear = true;
        newYearCountdownUs = countdownUs;
    }

    /// @brief If this frame is on New Year's Eve or New Year's Day, the
    /// midnight between them, in microseconds since 1970 (UTC); otherwise 0.
    int64_t newYearMidnight() const {
        return newYearMidnightUs(frameTimeUs, hours.utcOffsetMinutes);
    }

    /// @brief The year that starts at that midnight.
    int newYearYear() const;

    /// @brief Whether this frame is in the New Year's countdown (or the
    /// celebration after it), which the MegaTree plays in place of the loop.
    /// Never in the reel.
    bool newYear() const {
        if (!hasNewYear || !pos.on || reelPlaying) {
            return false;
        }
        int64_t midnight = newYearMidnight();
        return midnight != 0 &&
               frameTimeUs >= midnight - newYearCountdownUs &&
               frameTimeUs < newYearLightsOffUs(midnight);
    }

    /// @brief The fade level for the New Year's scene: in from black when
    /// the countdown starts, out to black at lights off, and full between,
    /// whatever the loop's scenes are doing.
    uint8_t newYearLevel() const;

    /// @brief Prints the commands.
    void printHelp();

    /// @brief Serves a phone page of buttons for this prop's commands on
    /// http://<prop>.local/ (RemoteCommands::setWebPage): back in step,
    /// status, stay on, a button per scene, and the specials this prop has
    /// (Santa, the menorah, Santa's face, Snake and Tetris, rainbow Leap, the
    /// New Year's countdown). Call once the animator has set the prop up
    /// (its set...() calls turn the specials on), after TimeService::start
    /// is fine. Show-schedule props only (not a playlist); WiFi builds only,
    /// otherwise it does nothing.
    /// @param title the page's heading, e.g. "MegaTree"
    void serveWebPage(const char* title);

    /// @brief The git commit this firmware was built from (git describe
    /// --always --dirty), e.g. "dd34a63" or "dd34a63-dirty".
    static const char* buildVersion();
};

}  // namespace show

#endif
