#!/usr/bin/env python3
"""Look for the props an Echo would find, and talk to them the way it does.

The indoor tree and the house string answer an Amazon Echo as Philips Hue
bridges, each with one light (show/src/ShowRemote.cpp, RemoteCommands::setAlexa).
This does what an Echo does when you say "Alexa, discover devices", so you can
see a prop is answering before asking Alexa:

    show/alexa_check.py                  # who answers the SSDP search, and their lights
    show/alexa_check.py indoortree.local # skip the search: just that prop's light
    show/alexa_check.py indoortree.local off
    show/alexa_check.py indoortree.local on
    show/alexa_check.py indoortree.local 20   # 20 percent (of 255), and on
    show/alexa_check.py --listen         # print every SSDP search on the network
                                         # for 90 s: run, then discover in the Alexa app
    show/alexa_check.py --raw 192.168.1.50    # everything a bridge sends, verbatim
                                         # (to compare WLED's answers with ours)

Standard library only. Real Hue bridges and other WLED-style lights on the
network answer the search too; they're listed, and left alone.
"""

import json
import socket
import sys
import time
import urllib.request

SSDP = ("239.255.255.250", 1900)
SEARCH = (
    "M-SEARCH * HTTP/1.1\r\n"
    "HOST: 239.255.255.250:1900\r\n"
    'MAN: "ssdp:discover"\r\n'
    "MX: 2\r\n"
    "ST: urn:schemas-upnp-org:device:basic:1\r\n"
    "\r\n"
)


def search(seconds=3.0, raw=None):
    """Multicasts an M-SEARCH, and returns {ip: LOCATION} for each answer.
    With raw (a dict), also keeps every answer verbatim: raw[ip] = [text, ...]."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 2)
    s.settimeout(0.3)
    found = {}
    end = time.time() + seconds
    sends = 0
    while time.time() < end:
        if sends < 3:
            s.sendto(SEARCH.encode(), SSDP)  # UDP gets lost; ask a few times
            sends += 1
        try:
            data, (ip, _) = s.recvfrom(2048)
        except socket.timeout:
            continue
        text = data.decode(errors="replace")
        if raw is not None:
            raw.setdefault(ip, []).append(text)
        for line in text.split("\r\n"):
            if line.lower().startswith("location:"):
                found[ip] = line.split(":", 1)[1].strip()
    return found


def http(method, url, body=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(url, data=data, method=method)
    if data is not None:
        req.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(req, timeout=5) as r:
        return r.read().decode(errors="replace")


def lights(host):
    """Asks the bridge for a user name, then its lights, as an Echo does."""
    base = f"http://{host}/api"
    user = json.loads(http("POST", base, {"devicetype": "alexa_check"}))
    name = user[0]["success"]["username"]
    return base + "/" + name, json.loads(http("GET", f"{base}/{name}/lights"))


def show(host):
    try:
        desc = http("GET", f"http://{host}/description.xml")
    except Exception as e:  # noqa: BLE001 - say what went wrong and go on
        print(f"  {host}: no description.xml ({e})")
        return None
    name = desc.split("<friendlyName>")[1].split("</friendlyName>")[0] \
        if "<friendlyName>" in desc else "?"
    print(f"  {host}: {name}")
    try:
        api, ls = lights(host)
    except Exception as e:  # noqa: BLE001
        print(f"    (its API didn't answer like ours: {e})")
        return None
    for key, light in ls.items():
        st = light.get("state", {})
        bri = st.get("bri")
        pct = f", {round(bri * 100 / 254)}%" if bri is not None else ""
        print(f'    light {key}: "{light.get("name")}" '
              f'{"on" if st.get("on") else "off"}{pct}')
    return api, ls


def listen(seconds=90.0):
    """Joins the SSDP group and prints who searches for what (and who says
    they're here), so you can see what an Echo sends during discovery."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"):
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(("", SSDP[1]))
    mreq = socket.inet_aton(SSDP[0]) + socket.inet_aton("0.0.0.0")
    s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)
    s.settimeout(0.5)
    print(f"Listening for SSDP for {seconds:.0f} s: start discovery in the "
          "Alexa app now. The first search from each address is printed in full.")
    seen = set()
    start = time.time()
    while time.time() - start < seconds:
        try:
            data, (ip, port) = s.recvfrom(4096)
        except socket.timeout:
            continue
        text = data.decode(errors="replace")
        first = text.split("\r\n", 1)[0]
        fields = {}
        for line in text.split("\r\n")[1:]:
            if ":" in line:
                k, v = line.split(":", 1)
                fields[k.strip().upper()] = v.strip()
        t = time.time() - start
        if first.startswith("M-SEARCH"):
            print(f"{t:6.1f}  {ip}:{port} searches for {fields.get('ST', '?')}")
            if ip not in seen:
                seen.add(ip)
                print("        " + text.strip().replace("\r\n", "\n        "))
        elif first.startswith("NOTIFY") and fields.get("NTS") == "ssdp:alive":
            key = (ip, fields.get("LOCATION"))
            if key not in seen:
                seen.add(key)
                print(f"{t:6.1f}  {ip} is here: {fields.get('LOCATION', '?')} "
                      f"({fields.get('SERVER', '')})")
    return 0


def raw_dump(host):
    """Everything host sends as a bridge, verbatim: its SSDP answers, its
    description.xml, and its API's answers to an Echo's first questions."""
    ip = socket.gethostbyname(host.split(":")[0])
    answers = {}
    search(raw=answers)
    print(f"=== SSDP answers from {ip} ({len(answers.get(ip, []))})")
    for a in answers.get(ip, []):
        print(a.rstrip() + "\n---")
    base = f"http://{host}"
    for method, path, body in (("GET", "/description.xml", None),
                               ("POST", "/api", {"devicetype": "alexa_check"})):
        print(f"=== {method} {path}")
        try:
            print(http(method, base + path, body))
        except Exception as e:  # noqa: BLE001
            print(f"(failed: {e})")
    try:
        api, ls = lights(host)
        print(f"=== GET /api/<user>/lights\n{json.dumps(ls, indent=1)}")
        for key in ls:
            print(f"=== GET /api/<user>/lights/{key}\n"
                  f"{http('GET', f'{api}/lights/{key}')}")
    except Exception as e:  # noqa: BLE001
        print(f"=== lights failed: {e}")
    return 0


def main(argv):
    if argv and argv[0] == "--listen":
        return listen(float(argv[1]) if len(argv) > 1 else 90.0)
    if argv and argv[0] == "--raw" and len(argv) > 1:
        return raw_dump(argv[1])
    if not argv or argv[0] in ("-h", "--help"):
        if argv:
            print(__doc__)
            return 0
        found = search()
        if not found:
            print("Nothing answered the search. Is this computer on the same "
                  "network as the props (not a guest network)?")
            return 1
        print(f"{len(found)} answered the search:")
        for ip, loc in sorted(found.items()):
            if "description.xml" in loc:
                show(ip)
            else:
                print(f"  {ip}: {loc} (something else)")
        return 0
    host = argv[0]
    got = show(host)
    if got is None or len(argv) < 2:
        return 0 if got else 1
    api, ls = got
    what = argv[1].lower()
    if what == "on":
        body = {"on": True}
    elif what == "off":
        body = {"on": False}
    elif what.isdigit():
        body = {"on": True, "bri": max(1, min(254, round(int(what) * 254 / 100)))}
    else:
        print(f"on, off, or a percentage, not {argv[1]}")
        return 2
    for key in ls:
        print(f"  PUT {body}: {http('PUT', f'{api}/lights/{key}/state', body)}")
    time.sleep(0.5)  # a frame or two for the lights to catch up
    show(host)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
