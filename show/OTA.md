# Updating the show props over WiFi

The processor boards on the lawn (the tree, both arch controllers and the mini tree) take new
firmware over WiFi, so the laptop can stay inside:

```sh
ninja -C build-pb ShowTree_ota    # the over-the-air image (plain `ninja -C build-pb` builds it too)
show/push.py tree                 # push it to showtree.local
```

It's the processor board's over-the-air update scheme
(`led-processor-board/firmware/ota/README.md`), built into the show firmware. There's no bootloader
of our own. The RP2350's bootrom does the safe part:

- The 16 MB flash has two firmware slots, A and B. A push goes into the slot the board *isn't*
  running from, so the running show is never touched until the new image is written and checked
  (every 256-byte block read back from flash, plus a SHA-256 of the whole image).
- The board then reboots into the new slot as a "try before you buy" trial. The bootrom gives it
  16.7 s to commit itself, or the watchdog resets the board and the bootrom runs the old image
  again.
- The show firmware only commits once its WiFi is up, its update server is listening, and core 0
  has drawn a second of frames. So an image that can't run the lights, or can't take the *next*
  push, rolls itself back. A push that fails half way erases the half-written slot and the show
  carries on.

What it can't catch: an image that commits and then goes wrong minutes later. That board goes
back to the USB cable. Pushes are refused during a trial, so there's no stacking one on another.

Only processor board builds with WiFi (`show/wifi_secrets.cmake`) have it. The rtc-only builds and
the Pico 2 W builds don't.

## The props

| `show/push.py` name | Over USB | Over WiFi | Network name |
| --- | --- | --- | --- |
| `tree` | `ShowTree.uf2` (tree and topper) | `ShowTree_ota.uf2` | `showtree.local` |
| `arches1` | `ShowArches1.uf2` | `ShowArches1_ota.uf2` | `arches1.local` |
| `arches2` | `ShowArches2.uf2` | `ShowArches2_ota.uf2` | `arches2.local` |
| `mini` | `ShowMiniTree.uf2` | `ShowMiniTree_ota.uf2` | `minitree.local` |

Each firmware comes in two images. The plain one (`ShowTree.uf2`) is for USB and runs straight
away. The `_ota` one is the same firmware built "try before you buy", and it's what `push.py`
sends. A trial loaded over USB has to commit before it has joined WiFi. On the bench board, that
early commit left the WiFi join stuck (0 joins out of 7), while the plain image joined every time.

The names also go to the router with DHCP, so its client list shows which IP is which prop.

## Once per board, over USB

Each board needs the partition table and a first WiFi build over USB. After that it's WiFi only.
The partition table is the one from the processor board repo, already built:
`builds/ota/ota_partitions.uf2` in the project files.

On the Mac, from the MegaTree directory, with `show/wifi_secrets.cmake` in place:

```sh
cmake --preset processor-board      # should print "Show: over-the-air updates on"
ninja -C build-pb ShowTree ShowArches1 ShowArches2 ShowMiniTree
```

Then for each board, with its USB cable plugged in (one board at a time):

```sh
picotool reboot -u -f                     # running firmware -> BOOTSEL
picotool load ota_partitions.uf2          # the partition table
picotool reboot -u                        # reboot so the bootrom reads it, back to BOOTSEL
picotool partition info                   # should list Firmware A/B, WiFi firmware A/B, Settings, Show data
picotool load -x build-pb/ShowTree.uf2    # or ShowArches1/2, ShowMiniTree for that board
tio /dev/cu.usbmodem*                     # watch for "Time: on WiFi"
```

The plain image needs no commit: there's no trial over USB. Only images pushed over WiFi have to
reach WiFi to stick. (A WiFi build loaded with no partition table runs too, but can't take pushes.)

`S` over USB serial now has an `OTA:` line: the network name, the slot, committed or trial, and
how many pushes failed.

## From then on

```sh
show/push.py status            # every prop: firmware, slot, committed, taking updates
show/push.py tree              # push build-pb/ShowTree_ota.uf2 to the tree
show/push.py arches1 arches2   # one after the other
show/push.py all
```

`push.py` checks that the `.uf2` is that prop's firmware and that the board says it's running it,
so the arches' build can't go onto the tree. It waits for the board to come back and prints
`OK: running ShowTree from slot B, committed`, or `ROLLED BACK` if the new image didn't make it.
A push takes about 10 to 20 seconds. The lights stutter while it writes the flash (each 4 KB
erase pauses the core drawing them for about 50 ms), then go dark for a few seconds while the
board reboots, and the show picks up where the clock says it should be.

If `showtree.local` doesn't resolve, use the IP from the router or from the board's startup
output: `show/push.py tree --host 192.168.1.57`.

To beat on it: `show/push.py tree --stress 20` pushes the same image 20 times, flipping A, B,
A, B, and ends with `20/20 pushes came back running the new image`.

## Going back to USB

Any ordinary `.uf2` (StripTest, strand_order, an rtc-only build) still loads over USB with
`picotool load -f -x`. That wipes the OTA slot, but the partition table stays, so to get OTA back
just load the WiFi show build over USB again.

## Not safe against

Anyone on the show WiFi can push. Signed images would fix that, but they mean burning keys into
the RP2350's OTP, which can't be undone, so not this season.
