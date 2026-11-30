#!/usr/bin/env python3
"""Generate synthetic seed corpora for the fuzzers (no real network data)."""
import base64, json, os, struct, sys, zlib

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fuzz", "seeds")

def write(target, name, data):
    d = os.path.join(root, target)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, name), "wb") as f:
        f.write(data)

def ie(eid, body):
    return bytes([eid, len(body)]) + bytes(body)

def rsn(akms):
    body = bytes([1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, len(akms), 0])
    for a in akms:
        body += bytes([0, 0x0f, 0xac, a])
    return ie(48, body + b"\0\0")

# --- information elements: first byte selects the band
full = ie(0, b"Seed") + ie(11, [3, 0, 40, 0, 0]) + rsn([2, 4, 8, 9]) + ie(54, [0x34, 0x12, 1]) \
    + ie(70, [0x72, 0, 0, 0, 0]) + ie(127, [0, 0, 8]) + ie(45, [0] * 26) + ie(61, [36, 5] + [0] * 20) \
    + ie(191, [0] * 12) + ie(192, [1, 42, 50]) + ie(255, [35] + [0] * 20) \
    + ie(255, [36, 0, 0, 2, 0, 0xfc, 0xff, 37, 3, 39, 47, 0]) + ie(255, [108] + [0] * 8) \
    + ie(221, [0, 0x50, 0xf2, 1, 1, 0, 0, 0x50, 0xf2, 2, 1, 0, 0, 0x50, 0xf2, 2, 1, 0, 0, 0x50, 0xf2, 2])
write("fuzz_ieparser", "full", b"\x01" + full)
write("fuzz_ieparser", "open24", b"\x00" + ie(0, b"x"))
write("fuzz_ieparser", "enterprise6", b"\x02" + rsn([1, 3, 5, 12, 13]))

# --- nl80211: cmd byte + attributes
def nla(t, payload):
    l = 4 + len(payload)
    return struct.pack("<HH", l, t) + payload + b"\0" * ((4 - l % 4) % 4)

def u32(t, v): return nla(t, struct.pack("<I", v & 0xffffffff))
def u16(t, v): return nla(t, struct.pack("<H", v))
def u8(t, v): return nla(t, struct.pack("<B", v & 0xff))

mac = bytes([2, 0x11, 0x22, 0x33, 0x44, 0x55])
NEW_SCAN_RESULTS, NEW_INTERFACE, NEW_STATION = 34, 7, 19
AUTHENTICATE, ASSOCIATE, CONNECT, ROAM, DISCONNECT, DEAUTH = 37, 38, 46, 47, 48, 39
ATTR_IFINDEX, ATTR_IFNAME, ATTR_IFTYPE, ATTR_MAC, ATTR_WIPHY_FREQ, ATTR_SSID = 3, 4, 5, 6, 38, 52
ATTR_BSS, ATTR_STA_INFO, ATTR_FRAME, ATTR_STATUS_CODE, ATTR_REASON_CODE = 47, 21, 51, 72, 54
bss = nla(1, mac) + u32(2, 5180) + u32(7, -6000) + u32(10, 100) + u32(9, 1) + u16(5, 0x11) + nla(6, full)
write("fuzz_nl80211", "scan", bytes([NEW_SCAN_RESULTS]) + u32(ATTR_IFINDEX, 3) + nla(ATTR_BSS, bss))
write("fuzz_nl80211", "iface", bytes([NEW_INTERFACE]) + u32(ATTR_IFINDEX, 3) + nla(ATTR_IFNAME, b"wlan0\0")
      + u32(ATTR_IFTYPE, 2) + nla(ATTR_MAC, mac) + nla(ATTR_SSID, b"Seed") + u32(ATTR_WIPHY_FREQ, 2437))
rate = nla(1 + 16, struct.pack("<I", 8667))  # NL80211_RATE_INFO_BITRATE32 = 5? keep generic
sta = u8(7, 0xc9) + u8(13, 0xc8) + nla(8, u32(5, 8667)) + u32(11, 4) + u32(12, 1) + u32(16, 2)
write("fuzz_nl80211", "station", bytes([NEW_STATION]) + nla(ATTR_MAC, mac) + nla(ATTR_STA_INFO, sta))
frame = bytes([0xb0, 0, 0, 0]) + b"\x02" * 6 + mac + mac + b"\0\0" + bytes([2, 0, 2, 0, 0, 0])
write("fuzz_nl80211", "auth", bytes([AUTHENTICATE]) + u32(ATTR_IFINDEX, 3) + nla(ATTR_FRAME, frame))
write("fuzz_nl80211", "connect", bytes([CONNECT]) + u32(ATTR_IFINDEX, 3) + nla(ATTR_MAC, mac) + u16(ATTR_STATUS_CODE, 0))
write("fuzz_nl80211", "disconnect", bytes([DISCONNECT]) + u32(ATTR_IFINDEX, 3) + u16(ATTR_REASON_CODE, 3))

# --- roaming: 6 byte steps (kind, bssid, status, reason/alg, dt)
def step(kind, bss, status, alg, dt):
    return bytes([kind, bss, status, alg]) + struct.pack("<h", dt)
ft = step(10, 0, 0, 0, 0) + step(0, 1, 0, 3, 1000) + step(1, 1, 0, 0, 10) + step(2, 1, 0, 0, 10) + step(7, 1, 0, 0, 40)
hard = step(10, 0, 0, 0, 0) + step(4, 3, 1, 8, 500) + step(0, 1, 0, 1, 300) + step(2, 1, 0, 0, 200)
write("fuzz_roaming", "ft", ft)
write("fuzz_roaming", "hard", hard)
write("fuzz_roaming", "clockjump", step(10, 0, 0, 0, 0) + step(0, 1, 0, 3, 1000) + step(2, 1, 0, 0, -30000))

# --- heatmap
pts = b"".join(struct.pack("<fffB", x, y, s, f) for x, y, s, f in [(5, 5, -50, 3), (40, 30, -70, 1), (80, 60, -85, 6)])
write("fuzz_heatmap", "three", bytes([90, 70, 0, 20]) + pts)

# --- survey files
def png(w, h):
    raw = b"".join(b"\0" + b"\xff\xff\xff" * w for _ in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
survey = {
    "format": "signalsquirrel", "version": 1, "name": "Seed", "scale": 0,
    "floorPlan": base64.b64encode(png(32, 24)).decode(),
    "points": [{"id": 1, "x": 4, "y": 5, "time": "2026-11-30T10:00:00.000", "linkBssid": "02:00:00:00:00:01",
                "linkSignal": -50, "linkTxBitrate": 400,
                "samples": [{"bssid": "02:00:00:00:00:01", "ssid": "Seed", "freq": 5180, "signal": -50},
                            {"bssid": "02:00:00:00:00:02", "ssid": "Seed", "freq": 2437, "signal": None}]}],
    "catalogue": [{"bssid": "02:00:00:00:00:01", "ssid": "Seed", "freq": 5180, "width": 80, "phy": "ax",
                   "privacy": True, "rsn": True, "wpa1": False, "akms": ["PSK", "FT-PSK"], "rrm": True,
                   "rrmNeighborReport": True, "rrmBeaconReport": False, "btm": True, "mdie": True,
                   "mobilityDomain": 4660, "ftOverDs": False, "stations": 3, "utilization": 20}],
}
write("fuzz_survey", "full.ssq", json.dumps(survey).encode())
write("fuzz_survey", "minimal.ssq", b'{"format":"signalsquirrel","version":1}')
print("seeds written to", os.path.normpath(root))
