#!/usr/bin/env python3
"""Light a ruler at the bottom of the MegaTree's strands, from the house, to
count how many pixels lie on the ground on each strand.

    show/ruler.py 20             # the bottom 20 pixels of every strand
    show/ruler.py off            # back to the show
    show/ruler.py 30 --ip 192.168.1.157   # if showtree.local doesn't resolve

The pixels light in blocks of 5 from the bottom: red, white, green, white,
red, ... so "two blocks and three" is 13. Strands 1, 9, 17 and 25 (counting
from the left, from the street) have a blue pixel just above the top, to keep
count of the strands. It shows whatever the time, at the show's brightness,
and goes back to the show by itself after 20 minutes.

The same as R n over USB serial. Python standard library only; the tree
listens on UDP port 4243 (WiFi builds only).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reel  # noqa: E402  (its send() and prop names)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pixels", help="how many pixels to light at the bottom, or off")
    ap.add_argument("--ip", metavar="IP", help="the tree's address, instead of showtree.local")
    args = ap.parse_args()

    if args.pixels == "off":
        message = "RULER OFF"
    else:
        try:
            n = int(args.pixels)
        except ValueError:
            ap.error(f"want a number of pixels or off, not {args.pixels}")
        if not 1 <= n <= 200:
            ap.error("pixels has to be 1 to 200")
        message = f"RULER {n}"

    ips = {"tree": args.ip} if args.ip else {}
    r = reel.send(["tree"], ips, message)["tree"]
    if isinstance(r, tuple):
        reply = r[0]
        print(f"tree     {reply}")
        if not reply.startswith("OK"):
            sys.exit(1)
    else:
        print(f"tree     {r}")
        sys.exit(1)


if __name__ == "__main__":
    main()
