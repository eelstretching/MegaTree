#!/usr/bin/env python3
"""Run the props' serial commands over WiFi, on one prop or all of them at once.

    show/cmd.py status                 # S on every prop
    show/cmd.py status tree            # ...or just the tree
    show/cmd.py scene 3 tree arches1   # G 3: jump to scene 3 (Swirl)
    show/cmd.py rainbow                # W: Leap in rainbow colors, every prop together
    show/cmd.py rainbow 2              # W 2: Leap2
    show/cmd.py normal                 # N: back to the schedule, in step
    show/cmd.py raw "G 5" mini         # any command, as typed on the serial port
    show/cmd.py shell tree             # type commands at one prop, like a serial terminal
    show/cmd.py status --ip tree=192.168.1.157   # if showtree.local doesn't resolve
    show/cmd.py next indoor            # the indoor tree's next pattern
    show/cmd.py next house             # the house string's next pattern

Commands (the serial command in brackets; `show/cmd.py help tree` prints the
prop's own help):

    status          [S]    the time, the scene, show hours, WiFi, OTA, core 1
    log             [L]    the prop's log (survives a reboot)
    scene N         [G N]  jump to scene N and stay on (out of step until normal)
    on              [A]    stay on all the time, ignoring the show hours
    normal          [N]    back to normal: the schedule, in step with the others
    ntp             [T]    sync the clock with NTP now
    menorah [N]     [M]    Hanukkah's scene now, with N candles (1-8) if given
    santa           [F]    Santa flies over the tree now (tree only)
    citgo           [C]    the Citgo scene now, with the Citgo sign on the tree
    santaface       [H]    the Citgo scene now, with Santa's face on the tree
    snake           [P 1]  Candy cane now, with Snake playing itself on the tree
    tetris          [P 2]  Candy cane now, with Tetris playing itself on the tree
    rainbow [2]     [W]    Leap (or Leap2) now, in rainbow colors
    reel            [V]    the showcase reel from the next whole minute
                           (show/reel.py starts it with a lead time and a clock check)
    ruler N|off     [R N]  light the bottom N pixels of each strand (tree only)
    strands [N|off] [O]    every strand red, green, blue, ... from the left, to
                           spot a duplicated strand; N lights strand N alone,
                           white; off goes back to the show (tree only)
    newyear [N]     [Y N]  New Year's Eve dry run: N seconds (60 if left out)
                           before midnight; back by itself at 12:15 pretend
                           time, or with normal (Y 6100: the tree's countdown
                           starting)
    next            [J]    the next scene or pattern (indoor tree, house
                           string, office tree)
    back            [K]    the pattern before (indoor tree, house string)
    help            [?]    the prop's list of commands
    raw "CMD"              any command at all
    shell                  an interactive session with one prop (quit to leave)

Props: tree, arches1, arches2, mini, or all (the default, except santa,
ruler and strands, which default to the tree). The indoor tree (indoor) and the
house string (house) aren't in all, since their commands mean other things;
name them (next and back default to the indoor tree). Commands go to every prop at the same
moment, so ones that put a prop out of step (scene, rainbow, citgo, ...)
keep them together when sent to all.

The props listen on TCP port 4244 (WiFi builds only). By hand:
`nc showtree.local 4244`. Python standard library only.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import threading

PORT = 4244

# prop: network name (the same as show/push.py and show/reel.py)
PROPS = {
    "tree": "showtree",
    "arches1": "arches1",
    "arches2": "arches2",
    "mini": "minitree",
    "indoor": "indoortree",
    "house": "housestring",
}
# The lawn: what "all" means, and where commands go if no prop is named.
LAWN = ["tree", "arches1", "arches2", "mini"]

# name: (serial command, how many arguments it takes at most, default props)
COMMANDS = {
    "status": ("S", 0, None),
    "log": ("L", 0, None),
    "scene": ("G", 1, None),
    "on": ("A", 0, None),
    "normal": ("N", 0, None),
    "ntp": ("T", 0, None),
    "menorah": ("M", 1, None),
    "santa": ("F", 0, ["tree"]),
    "citgo": ("C", 0, None),
    "santaface": ("H", 0, None),
    "snake": ("P 1", 0, None),
    "tetris": ("P 2", 0, None),
    "rainbow": ("W", 1, None),
    "reel": ("V", 0, None),
    "ruler": ("R", 1, ["tree"]),
    "strands": ("O", 1, ["tree"]),
    "newyear": ("Y", 1, None),
    "next": ("J", 0, ["indoor"]),
    "back": ("K", 0, ["indoor"]),
    "help": ("?", 0, None),
}

# The prompt that ends each reply: "showtree> " at the start of a line.
PROMPT = re.compile(rb"(?:^|\n)[\w.-]+> $")


class Prop:
    """One connection to one prop's command socket."""

    def __init__(self, host, timeout=10):
        self.sock = socket.create_connection((host, PORT), timeout=timeout)
        self.buf = b""
        greeting = self.read_reply()
        if "busy" in greeting:
            raise OSError(greeting.strip())

    def read_reply(self):
        """Everything up to the next prompt (without it)."""
        while True:
            m = PROMPT.search(self.buf)
            if m:
                text = self.buf[:m.start() + (1 if m.group().startswith(b"\n") else 0)]
                self.buf = b""
                return text.decode(errors="replace")
            data = self.sock.recv(4096)
            if not data:
                text = self.buf.decode(errors="replace")
                self.buf = b""
                if text:
                    return text
                raise OSError("the prop closed the connection")
            self.buf += data

    def run(self, command):
        self.sock.sendall(command.encode() + b"\n")
        return self.read_reply()

    def close(self):
        try:
            self.sock.sendall(b"quit\n")
        except OSError:
            pass
        self.sock.close()


def host(prop, ips):
    return ips.get(prop) or f"{PROPS[prop]}.local"


def connect_all(props, ips):
    """Connects to every prop at once; returns {prop: Prop or error string}."""
    results = {}

    def one(p):
        try:
            results[p] = Prop(host(p, ips))
        except OSError as e:
            results[p] = f"NO ANSWER from {host(p, ips)} ({e})"

    threads = [threading.Thread(target=one, args=(p,)) for p in props]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return results


def run_everywhere(props, ips, command):
    """Connects to every prop first, then sends the command to them all at the
    same moment, so they act on it together. Returns {prop: reply}."""
    conns = connect_all(props, ips)
    replies = {p: c for p, c in conns.items() if isinstance(c, str)}
    live = {p: c for p, c in conns.items() if not isinstance(c, str)}
    go = threading.Barrier(len(live)) if live else None

    def one(p, c):
        try:
            go.wait()
            replies[p] = c.run(command)
        except (OSError, threading.BrokenBarrierError) as e:
            replies[p] = f"FAILED ({e})"
        finally:
            c.close()

    threads = [threading.Thread(target=one, args=(p, c)) for p, c in live.items()]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return {p: replies[p] for p in props}


# The start of a prop's help. A prop answers a command its firmware doesn't
# know with its help, so seeing this after anything but help means the prop
# needs a newer build.
HELP_START = "Show commands (type one"


BUILD = re.compile(r"Build: ([0-9a-zA-Z.-]+)")


def local_build():
    """This checkout's commit, the way the firmware names its build."""
    try:
        out = subprocess.run(["git", "describe", "--always", "--dirty", "--abbrev=7"],
                             cwd=os.path.dirname(os.path.abspath(__file__)),
                             capture_output=True, text=True, timeout=5)
        return out.stdout.strip() or None
    except (OSError, subprocess.SubprocessError):
        return None


def check_builds(replies):
    """After a status: flag any prop running a different commit from this
    checkout (or from each other)."""
    here = local_build()
    def commit(v):
        return v[:-len("-dirty")] if v.endswith("-dirty") else v

    print()
    for p, text in replies.items():
        if text.startswith(("NO ANSWER", "FAILED")):
            continue
        m = BUILD.search(text)
        if not m:
            print(f"{p:8} build unknown (firmware from before builds were named); "
                  f"build and show/push.py {p}")
            continue
        v = m.group(1)
        note = ""
        if here and commit(v) != commit(here):
            note = f"  <- not this checkout ({here}); build and show/push.py {p}"
        print(f"{p:8} build {v}{note}")


def show(replies, command=""):
    ok = True
    for p, text in replies.items():
        if text.startswith(("NO ANSWER", "FAILED")):
            ok = False
        letter = command.strip()[:1]
        if letter and letter != "?" and text.lstrip().startswith(HELP_START):
            print(f"{p:8} doesn't know '{command.strip()}': its firmware is older than "
                  f"this cmd.py. Build from main and show/push.py {p}.")
            ok = False
            continue
        lines = text.rstrip("\n").split("\n")
        if len(lines) == 1:
            print(f"{p:8} {lines[0]}")
        else:
            print(f"== {p} ==")
            print("\n".join(lines))
    return ok


def shell(prop, ips):
    try:
        c = Prop(host(prop, ips))
    except OSError as e:
        sys.exit(f"{prop}: NO ANSWER from {host(prop, ips)} ({e})")
    print(f"Connected to {host(prop, ips)}. Serial commands as usual; ? for help, "
          "quit (or Ctrl-D) to leave.")
    try:
        while True:
            try:
                line = input(f"{prop}> ")
            except EOFError:
                print()
                break
            if line.strip() in ("quit", "exit"):
                break
            print(c.run(line), end="")
    except (OSError, KeyboardInterrupt) as e:
        if isinstance(e, OSError):
            print(f"\n{prop}: {e}")
    finally:
        c.close()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", help="one of: " + ", ".join([*COMMANDS, "raw", "shell"]))
    ap.add_argument("rest", nargs="*", metavar="ARG/PROP",
                    help="the command's argument, if any, then props (default: all)")
    ap.add_argument("--ip", action="append", default=[], metavar="PROP=IP",
                    help="use this address for a prop instead of its .local name")
    args = ap.parse_intermixed_args()

    ips = {}
    for spec in args.ip:
        prop, _, ip = spec.partition("=")
        if prop not in PROPS or not ip:
            ap.error(f"--ip wants PROP=IP, e.g. tree=192.168.1.157, not {spec}")
        ips[prop] = ip

    props = [a for a in args.rest if a in PROPS or a == "all"]
    extra = [a for a in args.rest if a not in props]
    if "all" in props:
        props = list(LAWN)

    name = args.command.lower()
    if name == "shell":
        if len(props) != 1 or extra:
            ap.error("shell talks to one prop: show/cmd.py shell tree")
        shell(props[0], ips)
        return
    if name == "raw":
        if len(extra) != 1:
            ap.error('raw wants one command, quoted if it has a space: show/cmd.py raw "G 3"')
        line = extra[0]
        props = props or list(LAWN)
    elif name in COMMANDS:
        letter, most, default_props = COMMANDS[name]
        if len(extra) > most:
            ap.error(f"{name} takes {'no argument' if most == 0 else 'one argument'}; "
                     f"didn't understand {' '.join(extra)} (props are {', '.join(PROPS)}, all)")
        if name == "ruler":
            if not extra:
                ap.error("ruler wants a number of pixels, or off")
            arg = "" if extra[0] == "off" else extra[0]
        elif name == "strands":
            # O, O n, or O off: the firmware takes off as a word.
            arg = extra[0] if extra else ""
            if arg and arg != "off" and not arg.isdigit():
                ap.error("strands takes a strand number, off, or nothing")
        elif name == "scene" and not extra:
            ap.error("scene wants a scene number (show/cmd.py help tree lists them)")
        else:
            arg = extra[0] if extra else ""
        if arg and arg != "off" and not arg.isdigit():
            ap.error(f"{name} wants a number, not {arg}")
        line = f"{letter} {arg}".strip()
        props = props or default_props or list(LAWN)
    else:
        ap.error(f"unknown command {args.command}; pick from "
                 + ", ".join([*COMMANDS, "raw", "shell"]))

    replies = run_everywhere(props, ips, line)
    ok = show(replies, line)
    if line.strip()[:1] in ("S", "s"):
        check_builds(replies)
    if not ok:
        sys.exit(1)


if __name__ == "__main__":
    main()
