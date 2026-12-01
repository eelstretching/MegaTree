#ifndef SANTA_FLIGHT_H
#define SANTA_FLIGHT_H

#pragma once

#include "Animation.h"
#include "SantaTeam.h"

/// @brief Santa's sleigh and reindeer flying across the tree over another
/// animation (the Hearth glow, in the show). Now and then the background dims
/// and the team flies across from right to left, climbing as it goes, with
/// sparkles trailing behind the sleigh; then the background comes back up.
/// See SantaTeam.h for the pictures and the flight.
///
/// Flights go by the time since the animation started (the scene start, in
/// the show), so every prop and every reboot agrees on when they are.
class SantaFlight : public Animation {
    Animation* background;
    santa::Flight flight;
    int64_t firstUs;
    int64_t everyUs;
    /// @brief When a flight asked for with flyNow() started, or -1.
    int64_t askedAtUs = -1;
    bool flyPending = false;

    /// @brief How far into a flight we are, or -1 if there's none.
    int64_t intoFlight(int64_t t) const;

   public:
    /// @param canvas the tree
    /// @param background what to fly over; it's stepped every frame
    /// @param firstUs when the first flight starts, after the start
    /// @param everyUs how often flights start after that, or 0 for only the
    /// first one; with firstUs < 0, only when asked (flyNow())
    SantaFlight(Canvas* canvas, Animation* background, int64_t firstUs,
                int64_t everyUs,
                const santa::FlightShape& shape = santa::FlightShape());

    /// @brief Starts a flight at the next step, whatever the schedule says.
    void flyNow() { flyPending = true; }

    /// @brief How long one flight takes.
    int64_t flightUs() const { return flight.durationUs(); }
    int64_t getFirstUs() const { return firstUs; }
    int64_t getEveryUs() const { return everyUs; }

    int getFPS() override { return 0; }
    void init() override;
    void startClock(uint64_t now) override;
    void setFrameTime(uint64_t now) override;
    bool step() override;
    void finish() override { background->finish(); }
};

#endif
