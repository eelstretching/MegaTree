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
// WiFi builds only; in the others take() is never true.

#include <stdint.h>

namespace show {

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
};

}  // namespace show
