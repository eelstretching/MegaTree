#!/usr/bin/env python3
"""Push new show firmware to the props on the lawn over WiFi (see show/OTA.md).

    show/push.py status              # what every prop is running, slot A or B, committed or not
    show/push.py tree                # push build-pb/ShowTree_ota.uf2 to showtree.local
    show/push.py arches1 arches2     # several props, one after another
    show/push.py all                 # every prop
    show/push.py tree --stress 10    # push the tree's image 10 times (A, B, A, B...)
    show/push.py tree --stress 5 --gap 90   # ...waiting 90 s after each push
    show/push.py tree --host 192.168.1.57   # if showtree.local doesn't resolve

Props: tree (ShowTree), arches1 (ShowArches1), arches2 (ShowArches2), mini (ShowMiniTree).

It pushes the "_ota" image of each firmware (ShowTree_ota.uf2 and so on), the try-before-you-buy
build; the plain ShowTree.uf2 is for USB. Each push writes the slot the prop isn't running from, checks it, and reboots into it as a trial.
The new image has to get WiFi, its update server and its lights going within 16.7 s, or the
bootrom puts the old one back. This script waits and says which happened.

Before pushing, it checks that the .uf2 is the right firmware for that prop and that the prop says
it's running that firmware, so the arches' build can't land on the tree. --force skips the second
check (e.g. to turn a board into a different prop).

Python standard library only. Uses ota_push.py from the led-processor-board checkout next to this
one (or $LPB_FIRMWARE_PATH).
"""
import argparse
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
LPB_FIRMWARE = os.environ.get(
    "LPB_FIRMWARE_PATH", os.path.join(REPO, "..", "led-processor-board", "firmware"))
sys.path.insert(0, os.path.join(LPB_FIRMWARE, "tools"))
try:
    import ota_push  # noqa: E402
except ImportError:
    sys.exit(f"can't find ota_push.py in {os.path.join(LPB_FIRMWARE, 'tools')}; "
             "check out led-processor-board next to MegaTree or set LPB_FIRMWARE_PATH")

# prop: (firmware name = the .uf2's OTA label, network name)
PROPS = {
    "tree": ("ShowTree", "showtree"),
    "arches1": ("ShowArches1", "arches1"),
    "arches2": ("ShowArches2", "arches2"),
    "mini": ("ShowMiniTree", "minitree"),
}


def host_for(prop, args):
    return args.host or f"{PROPS[prop][1]}.local"


def ask(prop, args):
    """The prop's hello line, parsed, or None if it doesn't answer."""
    try:
        return ota_push.parse_hello(ota_push.hello(host_for(prop, args), timeout=5))
    except OSError as e:
        return {"error": str(e)}


def status(props, args):
    if args.host:
        # One board at one address: asking it as every prop at once only
        # gets in its way (it takes one connection at a time).
        h = ask(props[0], args)
        if "error" in h:
            print(f"{args.host:16} NO ANSWER ({h['error']})")
        else:
            print(f"{args.host:16} {h.get('label', '?'):13} slot {h.get('slot', '?')}  "
                  f"{h.get('state', '?'):9}  updates {h.get('updates', '?')}")
        return
    with ThreadPoolExecutor(len(props)) as pool:
        answers = list(pool.map(lambda p: ask(p, args), props))
    for prop, h in zip(props, answers):
        name = f"{prop:8} {host_for(prop, args):16}"
        if "error" in h:
            print(f"{name} NO ANSWER ({h['error']})")
        else:
            print(f"{name} {h.get('label', '?'):13} slot {h.get('slot', '?')}  "
                  f"{h.get('state', '?'):9}  updates {h.get('updates', '?')}")


def push_one(prop, args):
    fw, _ = PROPS[prop]
    host = host_for(prop, args)
    path = os.path.join(args.build, f"{fw}.uf2" if args.plain else f"{fw}_ota.uf2")
    print(f"=== {prop}: {path} -> {host}")
    if not os.path.exists(path):
        print(f"  no {path}; build it first (ninja -C build-pb {fw}_ota)")
        return False
    try:
        image = ota_push.Image(path)
    except SystemExit as e:
        print(f"  {e}")
        return False
    if image.label != fw:
        print(f"  {path} isn't an over-the-air {fw} build (label {image.label}). Is "
              "show/wifi_secrets.cmake there, and is this a processor-board build?")
        return False
    print(f"  {image.describe()}")
    h = ask(prop, args)
    if "error" in h:
        print(f"  {host} doesn't answer ({h['error']})")
        return False
    if h.get("label") != fw and not args.force:
        print(f"  {host} says it's running {h.get('label')}, not {fw}; not pushing "
              "(--force to push anyway)")
        return False

    runs = args.stress or 1
    good = 0
    for n in range(runs):
        if runs > 1:
            print(f"--- push {n + 1}/{runs}")
        try:
            before = ota_push.push(host, image)
        except SystemExit as e:
            print(f"  {e}")
            if runs > 1:
                time.sleep(20)
            continue
        except OSError as e:
            print(f"  lost {host} during the push ({e}); the old image is still in charge")
            continue
        if ota_push.wait_for_board(host, image, before):
            good += 1
        elif runs > 1:
            time.sleep(20)  # a rollback or a slow board: let it settle
        if args.gap and n + 1 < runs:
            print(f"  waiting {args.gap} s before the next push")
            time.sleep(args.gap)
    if runs > 1:
        print(f"=== {prop}: {good}/{runs} pushes came back running the new image")
    return good == runs


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("props", nargs="+", metavar="PROP",
                    help="status, all, or any of: " + ", ".join(PROPS))
    ap.add_argument("--build", default=os.path.join(REPO, "build-pb"),
                    help="build directory with the .uf2s (default: build-pb)")
    ap.add_argument("--host", help="IP address or name to use instead of <prop>.local "
                    "(one prop only)")
    ap.add_argument("--stress", type=int, metavar="N", help="push N times (one prop only)")
    ap.add_argument("--gap", type=int, default=0, metavar="S",
                    help="with --stress, wait S seconds after each push before the next")
    ap.add_argument("--plain", action="store_true",
                    help="push the plain image (no try-before-you-buy, so no rollback if "
                    "it's broken); for testing")
    ap.add_argument("--force", action="store_true",
                    help="push even if the prop says it runs different firmware")
    args = ap.parse_args()

    want = args.props
    if want == ["status"]:
        status(list(PROPS), args)
        return
    if want == ["all"]:
        want = list(PROPS)
    bad = [p for p in want if p not in PROPS]
    if bad:
        ap.error(f"unknown prop {', '.join(bad)}; pick from status, all, {', '.join(PROPS)}")
    if (args.host or args.stress) and len(want) != 1:
        ap.error("--host and --stress go with one prop at a time")

    results = {p: push_one(p, args) for p in want}
    if len(results) > 1:
        print("=== " + ", ".join(f"{p} {'OK' if ok else 'FAILED'}" for p, ok in results.items()))
    sys.exit(0 if all(results.values()) else 1)


if __name__ == "__main__":
    main()
