# MegaTree

The Christmas show for the lawn (the MegaTree, its topper, the arches and the
mini tree), started from PicoLEDs' `examples/MegaTree`, as a standalone
Raspberry Pi Pico VS Code extension project that builds for the LED processor
board.

To build it, see
[Building for the processor board (command line)](#building-for-the-processor-board-command-line).

## Dependencies

Both are expected as sibling checkouts next to this one; override either
path at configure time if they live elsewhere.

| What | Default path | CMake override |
|---|---|---|
| [PicoLEDs](https://github.com/eelstretching/PicoLEDs) (animation library) | `../PicoLEDs` | `-DPICOLEDS_PATH=...` |
| [led-processor-board](https://github.com/eelstretching/led-processor-board) firmware (board header, DS3231 driver) | `../led-processor-board/firmware` | `-DLPB_FIRMWARE_PATH=...` |

## Board

`PICO_BOARD` defaults to `led_processor_board`. The show also builds for a
Pico 2 W with `-DPICO_BOARD=pico2_w`. (MegaTree used to build for the
universal-strip-controller too; that board has been dropped.)

## Changes from the PicoLEDs example

- Strips start at GPIO0 rather than GPIO2. The Pico build avoided GPIO0/1
  for UART0; on this board they're LED outputs and stdio UART is on GPIO36/37.
- Only the MegaTree program is included. `MicroTree` and `CanvasTest` stay
  in PicoLEDs.

## Leaping arches

`arches/` holds support for leaping arches, built as the `Arches` library:

- `Arch` is one arch: a segment of a `Strip`. Several arches wired end to end
  share one strip, so with 80-pixel arches, arch 0 is pixels 0-79, arch 1 is
  80-159, and so on. Positions are in show order: pixel 0 is the left foot,
  seen from the street, whichever foot the data comes in at (`ArchFeed`).
- `ArchSet` holds all the arches (every arch the same length) and renders
  them, the way `Canvas` does for the tree. It carves each strip you `add()`
  into arches and also numbers every pixel across all arches, for effects that
  travel from one arch to the next. Arches go in the show in the order their
  strips are added, whatever their pins, and `add(strip, feed)` says which
  end each strip is fed from: `ArchFeed::LEFT_FOOT` or
  `ArchFeed::RIGHT_FOOT`. Fed from the right, each arch on the strip is
  flipped and, with several arches on it, they're taken from the far end of
  the wire first. An arch can have two strands mounted back to back, each on
  its own strip and showing the same thing: `add(front, frontFeed, back,
  backFeed)` carves both strips the same way and gives each strip its own
  feed. Archimations draw on the arch as usual and both strands follow.
- `Archimation` is the 1D counterpart of PicoLEDs' `Animation`: override
  `init()` and `step()`. `MultiArchimation` and `TimedArchimation` match
  their PicoLEDs namesakes, and `ArchAnimator` runs a list of them like
  `Animator`/`RandomAnimator` (`setShuffle(true)` for random order).
  Like PicoLEDs' `Animator`, `ArchAnimator` draws at one fixed show rate (40
  fps by default) on frame boundaries of `clockUs()`, which a subclass can
  point at PicoComm's shared show clock. Archimations go by the clock
  (`getFPS()` 0, moving by `getFrameUs()`/`elapsedUs()`), so speeds and holds
  are given per second or in milliseconds and look the same at any frame
  rate. One with a non-zero `getFPS()` is stepped that many times a second.
- Starter Archimations: `Leap` (a ball with a fading tail runs up and
  over each arch in turn), `ArchRise` (arches fill from both feet to the
  apex, one by one or all together), `FillWipe` (arches fill from the feet
  with a set of colors, then black shifts in from the left foot, the right
  foot or the apex to clear them), `Cylon` (a red eye with a fading
  trail sweeps foot to foot and back on every arch, 1978 style) and
  `ArchFire` (a cozy hearth: flames flicker up both legs from the feet, and
  the fire now and then crackles and throws an ember that drifts up the leg).
- `ArchWiringCheck` is for setting up: each arch glows red, green or blue
  for its place in the show, its show-start foot is white, and a dot runs
  from that foot to the other. From the street the colors should run red,
  green, blue from the left with every white foot on the left.

The `LeapingArches` program runs them on a group of three 80-pixel arches with
the controller in the middle, two back-to-back strands per arch and one output
per strand: each arch's strands are on neighbouring outputs, so the left arch
is outputs 1 and 2, the middle 3 and 4, and the right 5 and 6 (GP2-GP7,
or GP0-GP5 on the LED processor board), with the left arch fed from its right
foot. Edit the `archWiring` table at the top to match how
a group is wired, and set `ARCH_WIRING_CHECK` to 1 to check it in the yard.

## Star topper

`topper/` holds support for a star tree topper, built as the `Topper` library.
It's laid out for HolidayCoro's [24" 3 row star](https://www.holidaycoro.com/product-p/123-24.htm)
(123-24): 90 nodes in three star-shaped rings of 20, 30 and 40, wired
innermost ring first on one output.

- `Topper` is the star: a run of pixels on a `Strip`, with its own
  `Renderer` like `ArchSet`. Each ring is a star outline with a node on every
  tip and valley and the same number along each edge. The topper works out
  where every pixel is (`getPixel()` gives x and y, the angle round from the
  top, the distance from the centre, the ring, and the nearest point), so
  animations can draw by position.
- Pixels are numbered clockwise round each ring from the top tip, as seen
  from the front, whatever the wiring. `setRingStart()` and
  `setRingReversed()` say where each ring's wire really starts and which way
  it runs. HolidayCoro wires them clockwise from the front, but doesn't say
  where they start, so the default (every ring starting at the top tip) is a
  guess.
- `TopperAnimation`, `MultiTopperAnimation`, `TimedTopperAnimation` and
  `TopperAnimator` are the topper's versions of the arch classes.
- Animations: `RadiatingRainbow` (rainbow rings radiating out from the
  middle, or falling in), `Pinwheel` (spinning blades of color, curled into a
  spiral with a twist: a rainbow spiral, a peppermint), `Shockwave` (bursts of
  color racing out to the tips), `RingChase` (a comet round each ring, the
  rings taking turns to go each way), `TopperStarlight` (a breathing gold
  glow with white glints), `PointChase` (the five points light in turn) and
  `ColorWipe` (colors sweep across the star from a new direction each time).
- `WiringCheck` shows whether the ring starts and directions are right; its
  header says how to read it.

The `StarTopper` program runs them on GPIO11. Set `WIRING_CHECK` to 1 in
`StarTopper.cpp` to run only the wiring check.

## Building for the processor board (command line)

Everything for the lawn (the show, the test programs) builds for the LED
processor board like this. Run it all from the MegaTree directory.

**1. Get the latest of everything.** MegaTree builds against its neighbours,
so pull all three:

```sh
for r in . ../PicoLEDs ../led-processor-board; do git -C $r pull; done
```

They have to sit side by side:

```
PicoLEDs/  MegaTree/  led-processor-board/
```

**2. Configure** (the first time, and again after a `git pull` that changes
any `CMakeLists.txt`; it's harmless to run every time):

```sh
cmake --preset processor-board
```

That makes `build-pb/`. With the VS Code Pico extension installed
(`~/.pico-sdk`), cmake finds the SDK and the Arm compiler by itself.
Without it, put `PICO_SDK_PATH=/path/to/pico-sdk` (2.3.x) in front.

Check what it printed about the show:

- `Show: over-the-air updates on`: it found `show/wifi_secrets.cmake`, so
  the show firmware has WiFi, NTP and OTA. This is the normal build.
- `Show: no SHOW_WIFI_SSID`: no WiFi file, so you get rtc-only builds.

**3. Build** what you need (or everything with plain `ninja -C build-pb`):

```sh
ninja -C build-pb ShowTree ShowArches1 ShowArches2 ShowMiniTree
```

**4. Flash** over USB, with the board plugged in and running:

```sh
picotool load -f -x build-pb/ShowTree.uf2
```

or, for a board that already has the OTA partition table and a WiFi build,
over the WiFi: `show/push.py tree` (see [show/OTA.md](show/OTA.md); a brand
new board needs `ota_partitions.uf2` loaded over USB first).

### What gets built

Every `.uf2` lands in `build-pb/`:

| Target | What it is |
| --- | --- |
| `ShowTree` | The show: MegaTree and star topper |
| `ShowArches1`, `ShowArches2` | The show: arches 1-3 and 4-6 |
| `ShowMiniTree` | The show: the mini tree |
| `MegaTree` | The old standalone tree animations |
| `LeapingArches`, `ArchPatternTest` | Arch animations; arch pattern test (`n`/`p`/space/`+`/`-`) |
| `MiniTreeCheck` | Mini tree wiring check |
| `StarTopper`, `TopperOrder`, `TopperOrderMini` | Star topper animations; topper pixel order checks |

### Rtc-only builds (no WiFi)

The show firmware with no WiFi, which keeps time from the DS3231 alone. To
make one without moving `show/wifi_secrets.cmake` out of the way, use a
second build directory with the SSID blanked:

```sh
cmake --preset processor-board -B build-rtc -DSHOW_WIFI_SSID=
ninja -C build-rtc ShowTree
picotool load -f -x build-rtc/ShowTree.uf2
```

It should print `Show: no SHOW_WIFI_SSID`. Loading one onto an OTA board
wipes its OTA slot; load the WiFi build over USB again to get OTA back.

## The indoor tree (budget board)

`ShowIndoorTree` (ShowIndoorTree.cpp) runs the real tree in the living room:
three strands of 400 seed pixels on the LED budget board (a Pico 2 W
carrier), strands top to bottom on J2 outputs 1-3 (GP0-2), the seed-pixel star
on output 4 (GP3). Traditional bulb looks (warm white, C9 multicolor,
twinkle, slo-glo, waves, chase, Starlight, TwinkleFox) fading one into the
next, about half an hour round, from power on. It needs `led-budget-board/`
checked out next to MegaTree too:

```sh
git -C ../led-budget-board pull
cmake --preset budget-board          # -> build-bb/
ninja -C build-bb ShowIndoorTree
picotool load -f -x build-bb/ShowIndoorTree.uf2
```

With `show/wifi_secrets.cmake` there (cmake prints `Show: answers to
<prop>.local (mDNS), no OTA`) it joins the WiFi and takes its commands from
anywhere in the house:

- **A phone**: http://indoortree.local/, a page of buttons (next, back,
  brighter, dimmer, each pattern).
- **A terminal**: `nc indoortree.local 4244`, or `show/cmd.py next indoor`,
  `show/cmd.py scene 3 indoor`, `show/cmd.py status indoor`.
- **Alexa**: see [Alexa](#alexa-indoor-tree-and-house-string) below.
- **Home Assistant**: a light with its patterns as effects, over MQTT, if the
  build has a broker; see [show/HOME_ASSISTANT.md](show/HOME_ASSISTANT.md).

No OTA (the Pico 2 W hasn't the processor board's flash layout): load it over
USB. Serial and network commands: `?` help, `S` status, `J`/`K` next/back,
`G n` hold pattern n, `N` carry on round the loop, `P` list, `+`/`-` and
`B n` brightness (boots at 40), `X`/`W` lights off/on (until a reboot), `D` dithering, `V n` / `U n` purple / blue glints a second in Fairy lights (0-12), `L` log. Settings (`-D...`):
`NUM_STRANDS`, `STRAND_LEN`, `START_PIN`, `STAR_PIN` (-1 for no star),
`BRIGHTNESS`, `ALEXA_NAME`.

## The house string (budget board)

`ShowHouseString` (ShowHouseString.cpp) runs a string of 100 bulb pixels in
the house on a budget board, string on J2 output 1 (GP0). Classic Christmas
patterns taking turns, about half an hour round: steady multicolor, twinkles,
slo-glo, Starlight, C9 twinkle, and chases that step a bulb at a time like an
old flasher (show/BulbChase: red-green chase, candy cane, Christmas color
wipe, multicolor crawl, gold marquee, red-green flash).

```sh
cmake --preset budget-board          # -> build-bb/
ninja -C build-bb ShowHouseString
picotool load -f -x build-bb/ShowHouseString.uf2
```

Same commands as the indoor tree (`?`, `S`, `J`/`K`, `G n`, `N`, `P`, `+`/`-`,
`B n`, `D`, `L`), plus `X`/`W` (lights off/on until the schedule next
changes; with WiFi it's on 4:30-11 pm by NTP, and always on until it knows
the time; `-DON_MINUTE=`/`-DOFF_MINUTE=` minutes after midnight), and `O`, the color check: bulbs go red, green, blue, dark,
dark from the controller end; `O` again tries the next color order, and
status says which `-DCOLOR_ORDER=` to build in (default `ORGB`). With WiFi
secrets: http://housestring.local/, `nc housestring.local 4244`,
`show/cmd.py next house`. Settings: `NUM_BULBS` (100), `DATA_PIN` (GP0 on the
budget board, GP2 on a bare Pico 2 W), `COLOR_ORDER`, `BRIGHTNESS` (64), `ALEXA_NAME`.

## Home Assistant (every WiFi prop)

With Home Assistant's MQTT broker in `show/wifi_secrets.cmake`
(`SHOW_MQTT_HOST`, `SHOW_MQTT_USER`, `SHOW_MQTT_PASSWORD`), the MegaTree,
arches, mini tree, indoor tree and house string each show up in Home
Assistant by MQTT discovery as a light: on/off, brightness, a color, and their
scenes or patterns as effects, with what they're really doing reported back.
Setup and details: [show/HOME_ASSISTANT.md](show/HOME_ASSISTANT.md).

## Alexa (indoor tree and house string)

In a WiFi build the indoor tree and the house string answer an Amazon Echo
themselves, the way WLED does: each pretends to be a Philips Hue bridge with
one dimmable light (SSDP on UDP 1900, the Hue API on port 80 next to the phone
page). No skill, no account, no computer in the middle.

1. Load the WiFi build on the prop.
2. "Alexa, discover devices" (or Devices, +, Add Device, Other in the Alexa
   app). Each shows up as a light: **Christmas tree** (the indoor tree) and
   **Christmas string** (the house string). Build with
   `-DALEXA_NAME='"Window lights"'` for another name.
3. "Alexa, turn off the Christmas tree", "turn on the Christmas string", "set
   the Christmas tree to 20 percent" (percent of full brightness, 255, so the
   tree's usual 40 is about 16%).

Off and on are `X` and `W`: the tree stays off until it's turned back on or
rebooted; the string stays off until its schedule next turns it on. For "turn
off the Christmas lights", make an Alexa group called *Christmas lights* with
both in it. If WLED's old light for the string is still in the Alexa app,
delete it.

`show/alexa_check.py` does what an Echo does, to check a prop is answering
before asking Alexa: with no arguments it lists who answers the search;
`show/alexa_check.py indoortree.local off` (or `on`, or `20`) turns it off.

## New Year's Eve countdown

New Year's Eve is part of the show (`ShowTree`), so there's nothing to load
on the night: on 31 December the show stays on until 12:15 am, and the
MegaTree leaves the loop at about 10:20 pm for the countdown, one pixel off
the ground going dark a second from the top down, then the last minute, the
last ten seconds and fireworks at midnight. `Y` on the serial port (or
`show/cmd.py newyear`) is a dry run. See "New Year's Eve" in
[show/README.md](show/README.md).

(It used to be a separate `NewYear` firmware; that's gone, replaced by the
show's version, which has the show's time keeping, WiFi, self-healing and
star.)

## Show docs

Build notes for the 2026 show, in `docs/`:

- [base-ring.md](docs/base-ring.md): the PEX half ring at the bottom of the
  tree that the strands tension against.
- [power.md](docs/power.md): power supplies, fuse blocks and the perfboard
  bank boards that give every strand one 3-wire cable, with wire sizes.
- [mini-trees.md](docs/mini-trees.md): the mini tree built from last year's
  pixels (one tree of 7 zig-zag strands in 2026; `MiniTreeCheck` checks its
  wiring).
- [christmas-2026-plan.md](docs/christmas-2026-plan.md): the week-by-week
  plan to Thanksgiving and the parts list, as of 2026-10-12.

## The coordinated show

`show/` holds the Christmas show that every prop plays together: one shared
schedule of scenes keyed to the time of day, with time kept by each board's
DS3231 and corrected over WiFi by NTP. `ShowTree` runs the MegaTree and the
star topper, and `ShowArches1`/`ShowArches2` the two groups of arches. See
[show/README.md](show/README.md).
