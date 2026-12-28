# Home Assistant (MQTT)

Every WiFi show prop can show up in Home Assistant by itself as a light, over
MQTT, all on the house network (no cloud): on/off, brightness, a color, and
its patterns as the light's effects. Home Assistant finds them with MQTT
discovery; there's nothing to set up per prop in Home Assistant.

| Prop | Firmware | Light in Home Assistant | Effects |
| --- | --- | --- | --- |
| MegaTree (and its star) | ShowTree | MegaTree (`light.showtree`) | Show, each scene, Solid color |
| Arches 1, Arches 2 | ShowArches1/2 | Arches 1, Arches 2 | Show, each scene, Solid color |
| Mini tree (and its star) | ShowMiniTree | Mini tree | Show, each scene, Solid color |
| Indoor tree (and its star) | ShowIndoorTree | Indoor tree | Loop, each pattern, Solid color |
| House string | ShowHouseString | House string | Loop, each pattern, Solid color |

The office tree and the office sign have no WiFi, so they aren't there.

## Setting it up

1. **A broker.** In Home Assistant: Settings, Add-ons, Add-on store,
   **Mosquitto broker**, Install, Start (and "Start on boot"). Then Settings,
   Devices & services: Home Assistant offers the **MQTT** integration it just
   found; Submit.
2. **A login for the props.** Settings, People, Users (turn on Advanced mode
   in your profile if Users isn't there), Add user, e.g. `picoleds`, with a
   password. The Mosquitto add-on lets any Home Assistant user log in.
3. **A fixed address for Home Assistant.** The props can't look up
   `homeassistant.local` (that's mDNS, and lwIP only answers it, it doesn't
   ask it), so give the Pi a DHCP reservation in the router and use its IP
   address.
4. **The broker in the build**, in the gitignored `show/wifi_secrets.cmake`
   next to the WiFi details:

   ```cmake
   set(SHOW_MQTT_HOST "192.168.1.20")   # Home Assistant's IP address
   set(SHOW_MQTT_USER "picoleds")
   set(SHOW_MQTT_PASSWORD "the password")
   # set(SHOW_MQTT_PORT 1883)           # the default
   ```

   cmake then says `Show: Home Assistant over MQTT, broker 192.168.1.20:1883`.
   (Or the `SHOW_MQTT_HOST` / `SHOW_MQTT_USER` / `SHOW_MQTT_PASSWORD`
   environment variables, or `-D` options. Nothing of it goes in git.)
5. **Build and load** as usual: `ninja -C build-pb` and `show/push.py all`
   for the lawn props; `ninja -C build-bb ShowIndoorTree ShowHouseString` and
   USB for the indoor ones.

Each prop appears in Settings, Devices & services, MQTT, named as above.
`S` on a prop's serial port (or `show/cmd.py status`) has a line saying
whether it's connected:

    Home Assistant: MQTT connected to 192.168.1.20:1883 (connected 1 time, 0 asks)

and `L` (the log) says when it connected, announced itself, lost the broker
or the WiFi, and why a connect failed (a wrong password says so).

## What each control does

**On / off** (and Alexa, the phone page and the serial port all agree with
it, since they're all the same state):

- *The lawn props* (MegaTree, arches, mini tree) keep their shared schedule.
  Off from Home Assistant holds until the schedule next changes: off at 8 pm
  stays off through lights out, and the show comes on as usual at 4:30 pm the
  next day. On outside the show hours runs the show until the schedule next
  changes (lights on at 4:30 the next day, then off at 11 as usual), in step
  with any other props that are on. `N` cancels either; so does a scene
  picked by hand (`G`, the phone page).
- *The house string*: the same, as its `X` and `W` already did.
- *The indoor tree*: `X` / `W`, off until turned back on or rebooted.

**Brightness** is the prop's brightness until a reboot: on the indoor props
what `+`, `-` and `B` set; on the lawn props the brightness the show fades
up to, in place of the one built in.

**Color**: the whole prop (and its star) in that one color, until another
effect is picked or `N`. The scene carries on underneath, so the lawn props
stay in step for when you go back to Show.

**Effects**:

- *Show* (lawn props): back in step with the other props, as `N`.
- *Loop* (indoor props): carry on round the loop, as `N`.
- *A scene / pattern*: as `G n`. On the lawn props that jumps to the scene and
  puts this prop out of step until Show; the effect then says which scene is
  playing as it moves on through the loop.
- *Solid color*: the last color picked (warm white to start).

What Home Assistant shows is always how the prop really is: a change made
from the serial port, the phone page, `show/cmd.py`, Alexa or the schedule
shows up there within a frame or two.

## What goes over MQTT

For the MegaTree (network name `showtree`; the others likewise):

| Topic | |
| --- | --- |
| `homeassistant/light/showtree/config` | the discovery config, retained: a JSON-schema light, `unique_id` `picoleds_showtree`, its effects, and the device (name, model, MAC, build, link to its phone page) |
| `picoleds/showtree/status` | `online` / `offline`, retained; `offline` is the last will, so the broker says it when the prop drops off |
| `picoleds/showtree/state` | the state, retained, whenever it changes: `{"state":"ON","brightness":64,"color_mode":"rgb","color":{"r":255,"g":150,"b":60},"effect":"Show"}` |
| `picoleds/showtree/set` | commands, in the same JSON |
| `homeassistant/status` | when Home Assistant says `online` (it has restarted), every prop announces itself again |

The `unique_id` comes from the network name, so a prop keeps its entity
(and its history and automations) across new firmware and even a new board.
A bench board built with `-DSHOW_OTA_NAME_SUFFIX=-bench` is a separate light.

To watch or poke from the Mac (`brew install mosquitto`):

```sh
mosquitto_sub -h 192.168.1.20 -u picoleds -P '...' -v -t 'picoleds/#'
mosquitto_pub -h 192.168.1.20 -u picoleds -P '...' -t picoleds/showtree/set \
    -m '{"state":"ON","effect":"Candy cane"}'
```

## How it keeps out of the lights' way

The MQTT client (lwIP's) runs on core 1 with the rest of the WiFi, and never
waits on the network: a broker that's down, a wrong password or the WiFi
dropping only means trying again later, after 2, 4, 8, 16, 30 and then every
60 s (as soon as the WiFi is back, after a WiFi drop). Core 0, which draws
the lights, only swaps a few bytes with it once a frame, as it does for
Alexa. So the show runs the same with Home Assistant down, the broker down
or no WiFi at all, and with no broker in the build there's no MQTT code
running.

`show/test/test_home_assistant.cpp` checks the client on a computer against a
pretend broker (connect, last will, discovery, state, commands, Home
Assistant restarting, reconnecting); how to build it is at its top.
