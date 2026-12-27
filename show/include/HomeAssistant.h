#pragma once
//
// Home Assistant control over MQTT, local only (no cloud): each prop shows up
// in Home Assistant by itself (MQTT discovery) as one light, with on/off,
// brightness, a color and its patterns as the light's effects.
//
// What goes over MQTT, for a prop called showtree (its network name):
//
//   homeassistant/light/showtree/config   the discovery config, retained:
//                                         a JSON-schema light, unique_id
//                                         picoleds_showtree, and its device
//   picoleds/showtree/status              "online" / "offline", retained;
//                                         "offline" is the last will, so the
//                                         broker says it if the prop drops
//   picoleds/showtree/state               how the lights really are, JSON,
//                                         retained, sent whenever it changes
//                                         (from Home Assistant, the serial
//                                         port, the phone page or Alexa)
//   picoleds/showtree/set                 what Home Assistant asks for, JSON
//   homeassistant/status                  Home Assistant's own; when it says
//                                         "online" (it has restarted), every
//                                         prop announces itself again
//
// Core 1 runs the MQTT client with the rest of the WiFi (lwIP's MQTT app),
// and never waits on it: connecting, a broker that's down or a WiFi that's
// gone only means retrying later (every 2, 4, 8 ... up to 60 s). Core 0
// hands its state over and picks up asks once a frame (take(), state()), as
// it does for Alexa, so the lights carry on whatever MQTT is doing.
//
// The broker and its login come from show/wifi_secrets.cmake, with the WiFi
// details (kept out of git), e.g. for Home Assistant's Mosquitto add-on:
//
//   set(SHOW_MQTT_HOST "192.168.1.20")     # the broker's IP address
//   set(SHOW_MQTT_USER "picoleds")         # a Home Assistant user
//   set(SHOW_MQTT_PASSWORD "...")
//
// WiFi builds with SHOW_MQTT_HOST only; in the others take() is never true
// and the rest does nothing.

#include <stdint.h>

namespace show {

/// @brief What Home Assistant asked for (HomeAssistant::take). Anything it
/// didn't say is left at "not said".
struct LightAsk {
    int8_t on = -1;            // 1 on, 0 off, -1 not said
    int16_t brightness = -1;   // 1-255, or -1 not said
    bool hasColor = false;     // r, g, b say a color
    uint8_t r = 0, g = 0, b = 0;
    int16_t effect = -1;       // index into the effect list, or -1 not said
};

/// @brief How the lights really are (HomeAssistant::state).
struct LightState {
    bool on = false;
    uint8_t brightness = 0;     // 1-255
    uint8_t r = 255, g = 255, b = 255;
    int16_t effect = -1;        // index into the effect list, or -1 for none
    bool operator==(const LightState& o) const {
        return on == o.on && brightness == o.brightness && r == o.r &&
               g == o.g && b == o.b && effect == o.effect;
    }
    bool operator!=(const LightState& o) const { return !(*this == o); }
};

class HomeAssistant {
   public:
    /// @brief Core 0, before core 1 starts (TimeService::start does it).
    static void init();

    /// @brief Core 0, any time: be a light in Home Assistant, called name
    /// there ("MegaTree"), with these effects (Home Assistant's effect list,
    /// in order; take() and state() count from 0 in it). The strings and the
    /// list stay where they are (not copied). Calling it again (a new list)
    /// announces the light again.
    static void setLight(const char* name, const char* const* effects,
                         int effectCount);

    /// @brief Core 0, once a frame: whether Home Assistant has asked for
    /// something since last time; if so, do it. Asks that come in between
    /// two calls are merged (the later wins, field by field).
    static bool take(LightAsk& ask);

    /// @brief Core 0, once a frame (or whenever it changes): how the lights
    /// really are. Core 1 sends it on when it changes.
    static void state(const LightState& s);

    /// @brief Core 1, once a loop: connects, re-connects, sends what's due.
    /// Never waits.
    static void poll(bool wifiUp);

    /// @brief Core 0: one line for a status (S): whether there's a broker,
    /// and whether we're connected to it.
    static void printStatus();

    /// @brief Whether this build talks to Home Assistant at all.
    static bool enabled();
};

}  // namespace show
