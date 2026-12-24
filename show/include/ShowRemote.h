#pragma once
//
// The show's serial commands over WiFi: a plain TCP socket on port 4244
// that takes the same commands as the USB serial port (S, G n, W 2, ...),
// one per line, and sends back what the command printed, then a prompt
// ("showtree> "). show/cmd.py wraps it (show/cmd.py rainbow all), or by hand:
//
//     nc showtree.local 4244
//
// Core 1 runs the socket, with the rest of the WiFi. It hands each line to
// core 0, which runs it between frames through the same ShowDirector::command
// as the serial port, with printf copied into a buffer while it does, and
// core 1 sends that back. One connection at a time per prop; a second gets
// "busy". A connection that says nothing for 10 minutes is closed.
//
// A prop can also serve a web page of buttons for its commands (setWebPage),
// for a phone: http://<prop>.local/.
//
// And it can answer an Amazon Echo as a Philips Hue bridge with one dimmable
// light (setAlexa), the way WLED does, so "Alexa, turn off the Christmas
// tree" works with no skill or account: say "Alexa, discover devices" once.
//
// WiFi builds only; in the others take() is never true.

#include <stdint.h>

//
// A Christmas tree emoji as the favicon, for the phone pages' <head> (an
// inline SVG, so no second request to the prop for /favicon.ico).
#define SHOW_FAVICON_TREE \
    "<link rel=icon href='data:image/svg+xml,%3Csvg xmlns=%22http://www.w3.org/2000/svg%22 viewBox=%220 0 100 100%22%3E%3Ctext y=%22.9em%22 font-size=%2290%22%3E%F0%9F%8E%84%3C/text%3E%3C/svg%3E'>"

namespace show {

/// @brief What an Echo asked for (RemoteCommands::alexaTake).
struct AlexaAsk {
    int8_t on;           // 1 on, 0 off, -1 not said
    int16_t brightness;  // 1-255, or -1 not said
};

class RemoteCommands {
   public:
    static constexpr uint16_t kPort = 4244;

    /// @brief Core 0, before core 1 starts (TimeService::start does).
    static void init();

    /// @brief Core 1: starts listening, once the WiFi is up (it lasts across
    /// re-joins).
    static void start();

    /// @brief Core 1: once a loop, to send replies and time things out.
    static void poll();

    /// @brief Core 0, once a frame: whether there's a command from the
    /// network to run. If so, everything printed from now until done() goes
    /// back to whoever sent it (as well as out of the serial port).
    static bool take(char* cmd, int size);

    /// @brief Core 0: the command from take() has finished.
    static void done();

    /// @brief Core 0, before TimeService::start: also serve a web page on
    /// port 80 (http://<prop>.local/), for a phone. The page sends commands
    /// as GET /cmd?c=<command> and gets back what the command printed, as
    /// plain text; they go through the same queue as the socket's, so while
    /// one is running the other gets "busy". The page stays where it is (a
    /// string literal); props that don't call this serve nothing.
    static void setWebPage(const char* html);

    /// @brief Core 0, any time (core 1 picks it up): answer Echos as a Hue
    /// bridge (SSDP on UDP 1900, the Hue API on port 80, alongside any web
    /// page) with one dimmable light called deviceName, as Alexa will know
    /// it ("Christmas tree"). Stays where it is (a string literal).
    static void setAlexa(const char* deviceName);

    /// @brief Core 0, once a frame: whether an Echo has asked for something
    /// since last time; if so, do it.
    static bool alexaTake(AlexaAsk& ask);

    /// @brief Core 0, once a frame (or whenever it changes): how the lights
    /// really are, for when an Echo or the Alexa app asks. Brightness 1-255,
    /// shown in the app as a percentage of 255.
    static void alexaState(bool on, uint8_t brightness);
};

}  // namespace show
