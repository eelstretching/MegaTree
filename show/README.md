# The coordinated show

Every prop runs the same schedule and works out what to show from the time of
day, so the props change scene together without talking to each other.
PicoComm can take over the clock later without changing the schedule.

## The schedule

`include/ShowSchedule.h` holds it. The show runs from 4:30 to 11 pm Eastern
(UTC-5 all season, no daylight saving to worry about). It's a 24 minute loop
of scenes, counted from lights on, so the show opens with Hearth at 4:30 every
night and Hearth starts again at 4:54, 5:18, 5:42... Lights off at 11 comes 6
minutes into a loop, at the end of Hearth.

| Starts (min into the loop) | Scene | Length | MegaTree | Topper | Arches | Mini tree |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | Hearth | 6 min | Starlight | TopperStarlight | ArchFire | TwinkleFox |
| 6 | Classic | 3 min | ClassicLights multicolor slo-glo | slow RingChase | ArchGlow, warm white | ClassicLights multicolor twinkle |
| 9 | Swirl | 4 min | SweepingBands: red and white, then red and green | red, green and white Pinwheel | ArchBands, same colors | SweepingBands |
| 13 | Icicles | 3 min | Icicles | white ColorWipe | FillWipe, white and ice blue | Icicles |
| 16 | Leap | 1 min | two spirals, picked colors* | Pinwheel, picked colors* | Leap, arch 1 to 6 across both controllers, picked colors* | RotatingColumns, picked colors* |
| 17 | Leap2 | 1 min | RotatingRows then RotatingColumns, picked colors* | Pinwheel, picked colors* | Leap, picked colors* | RotatingRows, picked colors* |
| 18 | Candy cane | 2 min | red and white Marquees, or about one time in 3 Snake or Tetris playing itself (ArcadeScene) | Peppermint | ArchRise, red and white | red and white Marquees |
| 20 | Greetings | 2 min | TreeGreetings | gold PointChase | ArchGlow, red and green | red and green TwinkleFox |
| 22 | Citgo | 2 min | Boston's Citgo sign on green with twinkles (CitgoScene), or every other loop Santa's face on a snowy night (SantaFaceScene) | red, white and blue Pinwheel (Santa's face: red and white RingChase) | ArchGlow, green | warm twinkles on green |

Swirl's colors are in `include/SwirlColors.h`, shared by every prop: any
number of color sets, each two or more colors that the bands take in turn
(`{RGB::Red, RGB::Green, RGB::White}` for three), playing 2 minutes each and
easing into each other. How many bands, how far they wind and how fast they
turn are `SweepingBands::Shape`, set in ShowTree.cpp and ShowMiniTree.cpp.

\* Leap and Leap2 pick fresh colors every time they play
(`include/LeapColors.h`), the way last year's tree's RotRandRows did: a few
different colors at random from red, green, white, gold and ice blue, always
led by red or green (the spirals take the first two, the stripes and the star
four, the arches and the mini tree two or three). One run in four is a
rainbow instead, on every prop at once. The pick comes from the time the scene
started, so every prop (and a prop that reboots mid-scene) makes the same one,
and both arch controllers agree on the ball's colors. Each prop prints its
pick on serial (`Leap colors: ...`); `W` shows a rainbow Leap now.

On the eight nights of Hanukkah (4 to 11 December 2026, by the local date,
since the show starts after sundown) the MegaTree shows a menorah in place of
Greetings: a gold stand with the shamash raised in the middle and that night's
candles, right most first as seen from the street. The shamash lights first,
then the night's candles one by one, then the flames just flicker. The arches
glow blue and white, the mini tree twinkles blue and white, and both stars
run a slow blue and white chase.

Citgo is a Boston nod: the Citgo sign over Kenmore Square (the one you see
over the Green Monster) on the middle of the MegaTree, a white panel with the
red neon triangle over blue CITGO letters, on green with warm white, gold and
red twinkles all round it. Like the real neon, the solid middle of the
triangle strikes first with a stutter, then the outline, then both hold and go
dark together and start again, every 13 s. The layout and colors are in
`include/CitgoSign.h`.

Santa's face takes turns with the Citgo sign on the MegaTree: Santa the first
time round each night (4:30 pm), Citgo the next (4:54), and so on
(`santaFaceLoop()`). A red hat with a white trim and a pompom flopped over to
the right, a big red nose, rosy cheeks, two eyes and a white beard and
mustache, big enough to read from the street, on dark blue with white, ice
blue and warm white twinkles. It moves in place: the pompom shimmers and
glints, the nose glows, Santa winks every 17 s, and every 20 s he laughs, ho ho
ho, bouncing up 3 pixels three times with his mouth open. The other props show
the same in Citgo's slot either way. The layout and colors are in
`include/SantaFace.h`.

About one Candy cane in 3, the MegaTree plays Snake or Tetris instead, playing
itself, on a dim snowy night (`arcadeGame()` picks from the scene's start
time, so a reboot doesn't change it). Both play on a rectangle of cells that
are square from the street, mapped onto the cone (`include/ConeGrid.h`): each
cell is a few strands wide and as tall as that many strand gaps at its height,
so the grid fans out from tall cells at the bottom to short ones at the top,
every row at least 2 pixels, with a dark line between rows where they're tall
enough. Snake has 16 columns of 2 strands by 28 rows, from pixel 18 (above the
ground on every strand) to about 170; the snake (evergreen) hunts a red and
gold ornament, six moves a second. Tetris is the right way up, a well of 10
columns of 3 strands by 20 rows with gold walls on the outside strands, the
pieces in Christmas colors (ice blue, gold, purple, green, red, snow white,
coral), one row every 0.26 s. The AIs are the office sign's screensavers
(`include/TreeSnake.h`, `include/TreeTetris.h`). The other props keep doing
Candy cane. `P 1` / `P 2` (or `cmd.py snake` / `cmd.py tetris`) show them now.

Every scene fades in from black and out to black over 0.75 s, which hides
small differences between the props' clocks. Effects that go by the clock
(Starlight, Leap, ArchGlow, ArchFire...) start at the moment their scene
started, as every prop sees it, so they're in the same place on every prop
and pick up where they should after a reboot.

To change the show, change `kScenes` (lengths have to add up to a whole
number of loops a day) and what each program `set()`s for each scene.

## New Year's Eve

On 31 December the show runs from the usual 4:30 pm until 12:15 am
(`kNewYearCelebrateSeconds` after midnight, in `ShowSchedule.h`). The arches
and mini tree play the loop as usual all the way through. The MegaTree leaves
the loop when its countdown starts and plays `NewYearScene`
(`show/include/NewYearScene.h`) until lights off:

- **The countdown** (from about 10:20 pm): warm twinkles, and one pixel goes
  dark a second, from the top of the tree down, each height going out left to
  right, so the lit part is the time left. It counts only the pixels off the
  ground (`TreeBottoms.h`), so it takes 6,014 seconds with today's counts and
  starts at 10:19:46 pm. The pixel going out glows warm white.
- **The last minute**: the whole tree lights again, fast multicolor twinkles
  pulsing with each second, and the seconds left big across the middle.
- **The last ten seconds**: one big digit a second, zooming in.
- **Midnight**: a white flash, then fireworks until lights off, with the new
  year shimmering gold and white for the first minute. The star does slow
  glints through the countdown and colored bursts from midnight.

The digits and fireworks are laid out in street units (the same model as the
Citgo sign and Santa's face), high on the tree, so they're the right shape
from the street. It all goes by the show clock, so a reboot in the middle of
it comes straight back to the right place.

**Dry run**: `Y` moves the prop's clock to 60 seconds before midnight on the
coming New Year's Eve (`Y n` for n seconds before; `Y 6100` sees the
countdown start). `show/cmd.py newyear` does it on every prop at once, so
they stay together; `show/cmd.py newyear 300 tree` the tree alone. It's out of
step until `N`, and goes back to the real time by itself at the pretend
12:15 am, so a forgotten dry run can't leave a prop a day out.

The countdown draws on a computer too:

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Ishow/include show/test/preview_newyear.cpp -o /tmp/preview_newyear
/tmp/preview_newyear check       # the countdown order and that the digits fit
/tmp/preview_newyear ascii 7.5   # the tree 7.5 s before midnight
```

## The showcase reel (for filming)

`show/reel.py` puts every prop on the showcase reel at once: every scene, short,
one after another, so one take from the end of the driveway shows everything
with no editing. It's `kReel` in `include/ShowSchedule.h`:

| At | Scene | Length |
| --- | --- | --- |
| 0:00 | Hearth, with Santa flying over from 0:03 | 30 s |
| 0:30 | Classic | 12 s |
| 0:42 | Swirl | 15 s |
| 0:57 | Icicles | 12 s |
| 1:09 | Leap | 15 s |
| 1:24 | Leap2 | 15 s |
| 1:39 | Candy cane | 12 s |
| 1:51 | Greetings (MERRY CHRISTMAS) | 20 s |
| 2:11 | the menorah, tonight's candles or all 8 | 18 s |
| 2:29 | Citgo | 20 s |
| 2:49 | Santa's face (the tree; the rest as in Citgo) | 15 s |
| 3:04 | black, then round again | 3 s |

```sh
show/reel.py --in 90       # every prop, from the first whole minute at least 90 s away
show/reel.py --at 21:50    # from 9:50 pm
show/reel.py off           # back to the show
```

It sends each prop its start time (UDP port 4243, WiFi builds only), and every
prop plays the reel by its own NTP clock, so they start together. It prints
the start time and when each round starts, and each prop's clock against the
computer's. Start recording in the black before a round. The reel ignores the show hours, and each prop goes back to the
show by itself after 30 minutes, or on `N`. `V` over serial starts the reel on one prop from the next whole minute.

## Counting the pixels on the ground (the ruler)

`show/ruler.py` lights the bottom of every MegaTree strand from the house, so
you can count how many pixels lie on the ground on each one (the lawn slopes,
so it differs strand to strand):

```sh
show/ruler.py 20           # the bottom 20 pixels of every strand
show/ruler.py off          # back to the show
show/ruler.py 20 --ip 192.168.1.157   # if showtree.local doesn't resolve
```

The pixels come on in blocks of 5 from the bottom: red, white, green, white,
red, ... so "two blocks and three" is 13. Strands 1, 9, 17 and 25 from the left
have a blue pixel just above, to keep count of the strands. It shows at any
time of day and goes back to the show by itself after 20 minutes. `R n` over
serial does the same.

## The office tree (a showcase loop, no clock)

`ShowOfficeTree` (ShowOfficeTree.cpp) is the desk-size office tree: 23 columns
of WS2812B strip, 92 pixels each showing (100, the last 8 folded over the top), all the way round, on a processor board. It
plays the show's scenes, sized for it, in an 7.5 minute loop of 30 to 60
second scenes (`kOfficeShow`), from power on: no show hours, no WiFi, no
DS3231 time needed (`ShowDirector::setPlaylist`). Build it rtc-only so it
doesn't go looking for WiFi:

```sh
cmake --preset processor-board -B build-rtc -DSHOW_WIFI_SSID=
ninja -C build-rtc ShowOfficeTree
picotool load -f -x build-rtc/ShowOfficeTree.uf2
```

Settings (`-D...`): `OFFICE_PX` (pixels per column, the longest strip),
`OFFICE_TOP_FED=1` (pixel 1 at the top), `OFFICE_MIRROR=1` (greetings read
backwards), `OFFICE_FRONT` (the column the games and Santa's face center on),
`OFFICE_STRANDS` (23), `BRIGHTNESS` (24). Serial: `?` help, `S` status, `J` skip, `G n` hold scene
n, `N` carry on, `B n` brightness, `F`/`H`/`P n`/`W` jump to Santa, his
face, a game, a rainbow Leap, `O` strand colors, `X`/`U` try mirrored or
upside down. Previews of its pictures: show/test/preview_office.cpp.

## Keeping time

Core 1 does it (`src/ShowTime.cpp`):

- At start-up it reads the DS3231 right as its seconds tick over, which gets
  the time to about a millisecond instead of to the second.
- With WiFi, it asks `pool.ntp.org` at start-up and every 4 hours (best of 4
  tries), and sets the DS3231 from that, so the DS3231 is right for the next
  boot even if the internet goes away. Without a DS3231 it asks every 30
  minutes.
- It re-reads the DS3231 every 10 minutes, since the DS3231 keeps better time
  than the Pico's own crystal.

Core 0 eases into each correction at up to 1 ms a second, so nothing
stutters; it only jumps for corrections over half a second. Until it knows
the time, a prop stays dark.

The radio has to claim its PIO state machine before the LEDs claim theirs, so
`TimeService::start()` comes before `setup()` on the canvas, arches or topper.

## WiFi

Put the show network in `show/wifi_secrets.cmake` (it's gitignored):

```cmake
set(SHOW_WIFI_SSID "myssid")
set(SHOW_WIFI_PASSWORD "mypassword")
```

or pass `-DSHOW_WIFI_SSID=... -DSHOW_WIFI_PASSWORD=...` to cmake. With no SSID
the props build without the network and go by their DS3231s alone.

Processor board builds with WiFi also take new firmware over the WiFi, with
A/B slots and automatic rollback: `show/push.py tree`. See [OTA.md](OTA.md)
for the one-time USB setup per board.

With an MQTT broker in `show/wifi_secrets.cmake` too (`SHOW_MQTT_HOST`,
`SHOW_MQTT_USER`, `SHOW_MQTT_PASSWORD`), every WiFi prop shows up in Home
Assistant as a light: on/off, brightness, color, scenes as effects. See
[HOME_ASSISTANT.md](HOME_ASSISTANT.md).

## Building and flashing

```sh
cmake --preset processor-board      # or the usual cmake line with -DPICO_BOARD=led_processor_board
ninja -C build-pb ShowTree ShowArches1 ShowArches2
picotool load -f -x build-pb/ShowTree.uf2
```

| Firmware | Prop |
| --- | --- |
| `ShowTree.uf2` | MegaTree (GP0-31) and star topper (GP35, J2 pin 2) |
| `ShowArches1.uf2` | Arches 1-3, the left group seen from the street |
| `ShowArches2.uf2` | Arches 4-6, the right group |
| `ShowMiniTree.uf2` | The mini tree (7 strands of 200 on GP0-6) |

Arch wiring is LeapingArches': two strands per arch on neighbouring outputs.
`ShowArches*` also build for a Pico 2 W (outputs from GP2, DS3231 on
GP26/27). In `ShowMiniTree` each 200-pixel strand is a zig-zag of four 50-pixel columns,
a 50 x 28 canvas (check the wiring with `MiniTreeCheck` first). It also builds
for a Pico 2 W (strands on GP2-8), where with
no DS3231 it needs WiFi: it stays dark until NTP gives it the time.

## Testing

Over USB serial (`tio /dev/cu.usbmodem...`), one command per line:

| Command | Does |
| --- | --- |
| `S` | Status: local time, scene, fade level, where the time came from, the last NTP and RTC corrections |
| `A` | Run all the time, ignoring show hours, for daytime testing. Still in step with the other props. |
| `G n` | Jump to scene n (1-9) now. Puts this prop out of step until `N`. |
| `N` | Back to normal |
| `T` | Ask for NTP now |
| `M` | Hanukkah's scene now, the menorah with tonight's candles (all 8 if it isn't Hanukkah), blue and white on the arches and star. Out of step until `N`. |
| `M n` | The same with n candles (1-8). Until `N`, every Hanukkah scene lights n, so `A` then `M 3` shows night 3 each time round. |
| `C` | The Citgo scene now (any prop), with the Citgo sign on the MegaTree. Out of step until `N`. |
| `H` | The Citgo scene now (any prop), with Santa's face on the MegaTree. Out of step until `N`. |
| `W` / `W 2` | Leap (or Leap2) now, in rainbow colors (any prop). Out of step until `N`. |
| `R n` | (MegaTree) The ruler: the bottom n pixels of every strand in blocks of 5, for counting the ones on the ground (`show/ruler.py` does it over WiFi). `R` stops it. |
| `O` | (MegaTree, mini tree) Strand colors: every strand lit red, green, blue, red, ... from the left, so a strand carrying its neighbor's data shows as two of a color side by side. The first strand on each output board (1, 9, 17, 25) has a white band halfway up. The star counts as one more strand after the last (33 on the MegaTree, 8 on the mini tree) and lights too, show on or not. Prints which strand is which color. |
| `O n` / `O off` | Strand n alone, white, the rest dark (`O 33` / `O 8` for the star alone). `O off` (or `N`) goes back to the show; either stops itself after 20 minutes. |
| `V` | The showcase reel on this prop alone, from the next whole minute (`show/reel.py` does every prop at once). `N` stops it. |
| `Y` / `Y n` | New Year's Eve dry run (any prop): the clock to 60 (or n) seconds before midnight on the coming New Year's Eve. Out of step until `N`; back to the real time by itself at the pretend 12:15 am. See "New Year's Eve" above. |
| `F` | MegaTree only: Santa's sleigh and reindeer fly across the tree now, over Hearth. Out of step until `N`. In the show they fly over Hearth at 1:00, 3:00 and 5:00 (`SANTA_FIRST_S`, `SANTA_EVERY_S` in ShowTree.cpp). |

### The same commands over WiFi

WiFi builds also take every command above over the network, on TCP port 4244,
so there's no need to walk out to a prop with a laptop. `show/cmd.py` wraps
them, and sends to every prop at the same moment (so `scene`, `rainbow` and
the rest keep the props together when sent to all):

```sh
show/cmd.py status              # S on every prop
show/cmd.py status tree         # just the tree (tree, arches1, arches2, mini, all)
show/cmd.py scene 3             # G 3 everywhere
show/cmd.py rainbow 2           # W 2 everywhere
show/cmd.py normal              # N everywhere
show/cmd.py santa               # F (defaults to the tree)
show/cmd.py ruler 25            # R 25 (defaults to the tree); ruler off
show/cmd.py strands             # O: strands red, green, blue, ... (defaults to the tree)
show/cmd.py strands 8           # O 8: strand 8 alone; strands off
show/cmd.py log arches2         # L
show/cmd.py raw "M 3" tree      # any command as typed on the serial port
show/cmd.py shell tree          # type at one prop like a serial terminal
show/cmd.py status --ip tree=192.168.1.157   # if showtree.local doesn't resolve
```

`show/cmd.py -h` lists them all. By hand, `nc showtree.local 4244` gives a
`showtree> ` prompt; `quit` leaves. One connection per prop at a time (a
second is told the prop is busy), and an idle one is closed after 10 minutes.
Commands that change the show go in the prop's log (`L`), with who sent them.

Each prop also prints a status line at every scene change and once a minute.
The "NTP moved the clock" figure is roughly how far the DS3231 drifted since
the last sync.

To check sync, run `A` on two props and watch the Leap scene (at :13, :33 and
:53): the ball should go straight from arch 3 to arch 4.

The schedule has tests that run on a computer:

```sh
c++ -std=c++17 -Wall -Wextra -Ishow/include show/src/ShowSchedule.cpp show/test/test_schedule.cpp -o /tmp/test_schedule
/tmp/test_schedule
```

So does the tree's upright text (it prints the letters the way the street
sees them):

```sh
c++ -std=c++17 -Wall -Wextra -Ishow/include -I../PicoLEDs/include show/test/test_tree_text.cpp -o /tmp/test_tree_text
/tmp/test_tree_text
```

Santa's flight draws on a computer too, as text or as raw frames for a
preview:

```sh
c++ -std=c++17 -Wall -Wextra -Ishow/include show/test/preview_santa.cpp -o /tmp/preview_santa
/tmp/preview_santa ascii 12000000   # 12 s into a flight, as the street sees it
```

So does the Citgo sign (`R` lit neon, `r` dark, `B` the letters):

```sh
c++ -std=c++17 -Wall -Wextra -Ishow/include show/test/preview_citgo.cpp -o /tmp/preview_citgo
/tmp/preview_citgo ascii 5000000    # 5 s in, everything lit
```

And Santa's face (`b` beard, `m` mustache, `s` skin, `c` cheeks, `@` nose,
`<` `>` eyes, `h` hat, `t` trim, `P` pompom):

```sh
c++ -std=c++17 -Wall -Wextra -Ishow/include show/test/preview_santa_face.cpp -o /tmp/preview_santa_face
/tmp/preview_santa_face ascii 0
```

And Snake and Tetris (`check` plays 200 Candy canes of each and checks
nothing's drawn off the tree):

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Ishow/include show/test/preview_arcade.cpp -o /tmp/preview_arcade
/tmp/preview_arcade check
/tmp/preview_arcade ascii tetris 60000000
```
