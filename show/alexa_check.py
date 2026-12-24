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


def search(seconds=3.0):
    """Multicasts an M-SEARCH, and returns {ip: LOCATION} for each answer."""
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
        for line in data.decode(errors="replace").split("\r\n"):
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


def main(argv):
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
