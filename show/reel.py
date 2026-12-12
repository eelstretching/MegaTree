#!/usr/bin/env python3
"""Start the showcase reel on every prop at once, for filming the whole display.

    show/reel.py                 # every prop, from the next whole minute at least 30 s away
    show/reel.py --in 90         # ...at least 90 s away (time to walk to the end of the driveway)
    show/reel.py --at 21:50      # from 9:50 pm (24-hour, local time)
    show/reel.py tree arches1    # only some props
    show/reel.py off             # back to the normal show on every prop
    show/reel.py --ip tree=192.168.1.157   # if showtree.local doesn't resolve

The reel is every scene, short, one after another (the table is kReel in
show/include/ShowSchedule.h): Hearth with Santa flying over, Classic, Swirl,
Icicles, Leap, Leap2, Candy cane, Greetings, the menorah, the Citgo sign and
Santa's face. Then three
seconds of black, and round again. The black is the place to start and stop recording.
The props go by their own NTP clocks, so they all start together. They
ignore the show hours while the reel plays, and go back to the normal show
after 30 minutes, on `off`, or on N over serial.

Each prop answers with its own clock, and this script shows how far that is
from this computer's. A few tens of milliseconds is fine; seconds means a
prop has no NTP (it says "no clock" if it doesn't know the time at all).

Python standard library only. Props listen on UDP port 4243 (WiFi builds only).
"""
import argparse
import datetime
import os
import re
import socket
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = 4243

# prop: network name (the same as show/push.py)
PROPS = {
    "tree": "showtree",
    "arches1": "arches1",
    "arches2": "arches2",
    "mini": "minitree",
}


def reel_table():
    """[(name, seconds, flags)] and the gap, read from ShowSchedule.h so the two can't disagree."""
    with open(os.path.join(HERE, "include", "ShowSchedule.h")) as f:
        src = f.read()
    body = re.search(r"kReel\[\]\s*=\s*\{(.*?)\};", src, re.S).group(1)
    names = {"HEARTH": "Hearth", "CLASSIC": "Classic", "SWIRL": "Swirl", "ICICLES": "Icicles",
             "LEAP": "Leap", "LEAP2": "Leap2", "CANDY_CANE": "Candy cane", "GREETINGS": "Greetings",
             "CITGO": "Citgo"}
    scenes = []
    for scene, secs, flags in re.findall(r"\{\s*(\w+)\s*,\s*(\d+)\s*,\s*(\w+)\s*\}", body):
        name = names.get(scene, scene)
        flag_set = set(re.findall(r"\w+", flags))
        if "REEL_MENORAH" in flag_set:
            name = "Menorah"
        if "REEL_SANTA_FACE" in flag_set:
            name = "Santa's face"
        if "REEL_SANTA" in flag_set:
            name += " + Santa"
        scenes.append((name, int(secs)))
    gap = int(re.search(r"kReelGapSeconds\s*=\s*(\d+)", src).group(1))
    return scenes, gap


def resolve(prop, ips):
    if prop in ips:
        return ips[prop]
    return socket.gethostbyname(f"{PROPS[prop]}.local")


def send(props, ips, message):
    """Sends message to each prop a few times; returns {prop: reply or error}."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(0.2)
    addrs = {}
    results = {}
    for p in props:
        try:
            addrs[p] = resolve(p, ips)
        except OSError as e:
            results[p] = f"NO ANSWER (can't find {PROPS[p]}.local: {e})"
    by_addr = {a: p for p, a in addrs.items()}
    replies = {}
    for _ in range(3):
        for p, a in addrs.items():
            if p not in replies:
                sock.sendto(message.encode(), (a, PORT))
        until = time.time() + 0.7
        while time.time() < until and len(replies) < len(addrs):
            try:
                data, (a, _) = sock.recvfrom(200)
            except socket.timeout:
                continue
            except OSError:
                break
            if a in by_addr:
                replies[by_addr[a]] = (data.decode(errors="replace"), time.time())
        if len(replies) == len(addrs):
            break
    for p in addrs:
        results[p] = replies.get(p, f"NO ANSWER from {addrs[p]}")
    return results


def clock_note(reply, received):
    m = re.search(r"clock (\d+)", reply)
    if not m or m.group(1) == "0":
        return "no clock!"
    diff = int(m.group(1)) / 1000 - received
    return f"clock {diff * 1000:+.0f} ms from this computer's"


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("props", nargs="*", metavar="PROP",
                    help="off, or any of: " + ", ".join(PROPS) + " (default: all)")
    ap.add_argument("--in", dest="lead", type=int, default=30, metavar="S",
                    help="start at the first whole minute at least S seconds away (default 30)")
    ap.add_argument("--at", metavar="HH:MM", help="start at this local time instead")
    ap.add_argument("--ip", action="append", default=[], metavar="PROP=IP",
                    help="use this address for a prop instead of its .local name")
    args = ap.parse_args()

    off = "off" in args.props
    props = [p for p in args.props if p != "off"] or list(PROPS)
    bad = [p for p in props if p not in PROPS]
    if bad:
        ap.error(f"unknown prop {', '.join(bad)}; pick from off, {', '.join(PROPS)}")
    ips = {}
    for spec in args.ip:
        prop, _, ip = spec.partition("=")
        if prop not in PROPS or not ip:
            ap.error(f"--ip wants PROP=IP, e.g. tree=192.168.1.157, not {spec}")
        ips[prop] = ip

    if off:
        for p, r in send(props, ips, "REEL OFF").items():
            print(f"{p:8} {'off' if isinstance(r, tuple) else r}")
        return

    now = time.time()
    if args.at:
        hh, mm = (int(x) for x in args.at.split(":"))
        start = datetime.datetime.now().replace(hour=hh, minute=mm, second=0, microsecond=0)
        if start.timestamp() < now:
            start += datetime.timedelta(days=1)
        start = start.timestamp()
    else:
        start = (int(now + args.lead) + 59) // 60 * 60

    results = send(props, ips, f"REEL {int(start * 1000)}")
    for p, r in results.items():
        if isinstance(r, tuple):
            reply, received = r
            ok = reply.startswith("OK")
            print(f"{p:8} {'ok' if ok else reply:4}  {clock_note(reply, received)}")
        else:
            print(f"{p:8} {r}")

    scenes, gap = reel_table()
    total = sum(s for _, s in scenes) + gap
    t0 = datetime.datetime.fromtimestamp(start)
    print(f"\nThe reel starts at {t0:%-I:%M:%S %p} and goes round every {total // 60}:{total % 60:02d}"
          f" (then at {t0 + datetime.timedelta(seconds=total):%-I:%M:%S}, "
          f"{t0 + datetime.timedelta(seconds=2 * total):%-I:%M:%S}, ...):")
    at = 0
    for name, secs in scenes:
        print(f"  {at // 60}:{at % 60:02d}  {name} ({secs} s)")
        at += secs
    print(f"  {at // 60}:{at % 60:02d}  black ({gap} s)")
    print("It stops by itself after 30 minutes; show/reel.py off stops it now.")
    if not all(isinstance(r, tuple) for r in results.values()):
        sys.exit(1)


if __name__ == "__main__":
    main()
