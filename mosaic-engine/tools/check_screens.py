"""Checks the dashboard's screen list (videowall.py): the EDID reader on made-up screens, damaged
and random data, and, on Windows, that listing this machine's screens with their refresh rates and
EDID works without an error.  python tools/check_screens.py [path to videowall.py]"""
import os
import sys, importlib.util
path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "videowall.py")
spec = importlib.util.spec_from_file_location("vw", path); vw = importlib.util.module_from_spec(spec); spec.loader.exec_module(vw)
def dtd(clock_hz, ha, hb, va, vb):
    c = clock_hz // 10000
    return bytes([c & 255, c >> 8, ha & 255, hb & 255, (ha >> 8) << 4 | hb >> 8, va & 255, vb & 255, (va >> 8) << 4 | vb >> 8]) + bytes(10)
def base(name, timings, ext):
    b = bytearray(128); b[:8] = b"\x00\xff\xff\xff\xff\xff\xff\x00"
    m = (ord('T')-64) << 10 | (ord('O')-64) << 5 | (ord('L')-64); b[8], b[9] = m >> 8, m & 255
    b[10], b[11] = 0x53, 0x96; b[17] = 33; b[18], b[19] = 1, 3
    o = 54
    for t in timings: b[o:o+18] = t; o += 18
    b[o:o+18] = bytes([0,0,0,0xFC,0]) + name.encode().ljust(13, b"\n")[:13]; o += 18
    b[o:o+18] = bytes([0,0,0,0xFD,0,24,75,15,135,60]) + bytes(8)
    b[126] = ext
    return bytes(b)
def cta(blocks, dtds=()):
    body = b"".join(blocks); d = 4 + len(body)
    x = bytearray(128); x[0], x[1], x[2], x[3] = 2, 3, d, 0; x[4:d] = body
    o = d
    for t in dtds: x[o:o+18] = t; o += 18
    return bytes(x)
blk = lambda tag, body: bytes([tag << 5 | len(body)]) + bytes(body)
ok = True
def check(c, what):
    global ok; ok &= bool(c); print(("ok   " if c else "FAIL ") + what)
uhd30 = dtd(297000000, 3840, 560, 2160, 90)   # 3840x2160 at 30
uhd60 = dtd(594000000, 3840, 560, 2160, 90)   # 3840x2160 at 60
# 1: an HDMI 2.0 TV: 4K60 in full
e = vw.parse_edid(base("TCL Roku TV", [uhd60], 1) + cta([blk(2, [0x90, 97, 95, 16]), blk(3, [0x03,0x0C,0x00,0x10,0x00,0x38,60]), blk(3, [0xD8,0x5D,0xC4,1,120,0])]))
check(e["maker"] == "TOL" and e["product"] == "9653" and e["year"] == 2023 and e["name"] == "TCL Roku TV", f"maker, model, year and name ({e['maker']} {e['product']} {e['year']} {e['name']!r})")
check(e["preferred"] == {"width": 3840, "height": 2160, "hz": 60.0, "clockMHz": 594.0}, f"preferred picture {e['preferred']}")
check(e["uhd60"] == "yes" and e["hdmi2"] and e["maxClockMHz"] == 600 and e["rangeHz"] == [24, 75], f"takes 4K60, HDMI 2.0, 600 MHz ({e['uhd60']}, {e['hdmi2']}, {e['maxClockMHz']})")
# 2: an HDMI 1.4 input: 4K only at 30
e = vw.parse_edid(base("TV 1.4", [uhd30], 1) + cta([blk(2, [95, 16, 4]), blk(3, [0x03,0x0C,0x00,0x10,0x00,0x38,60])]))
check(e["uhd60"] == "no" and not e["hdmi2"] and e["maxClockMHz"] == 300 and e["preferred"]["hz"] == 30.0, f"4K at 30 only on an HDMI 1.4 input ({e['uhd60']}, {e['maxClockMHz']} MHz, prefers {e['preferred']['hz']} Hz)")
# 3: 4K60 only with halved colour
e = vw.parse_edid(base("TV 420", [uhd30], 1) + cta([blk(2, [95, 16]), blk(7, [0x0E, 97, 96])]))
check(e["uhd60"] == "4:2:0 only", f"4K60 only as 4:2:0 ({e['uhd60']})")
# 4: 4K60 as a timing in the extension, no VIC; and native-flagged VIC bytes aren't read as 4K60
e = vw.parse_edid(base("Mon", [uhd30], 1) + cta([blk(2, [0x90])], [uhd60]))
check(e["uhd60"] == "yes" and len(e["timings"]) == 2, f"4K60 found among the extension's timings ({e['uhd60']}, {len(e['timings'])} timings)")
e = vw.parse_edid(base("Mon", [uhd30], 1) + cta([blk(2, [0x80 | 33])]))
check(e["uhd60"] == "no", "a 'native' mode 33 is not mistaken for mode 97")
# 5: no extension, junk, short, and a block that lies about its length
e = vw.parse_edid(base("PC monitor", [dtd(148500000, 1920, 280, 1080, 45)], 0))
check(e["uhd60"] == "no" and e["preferred"]["hz"] == 60.0 and e["bytes"] == 128, f"a plain monitor without an extension ({e['preferred']})")
check(vw.parse_edid(b"") is None and vw.parse_edid(None) is None and vw.parse_edid(bytes(128)) is None and vw.parse_edid(base("x", [], 0)[:100]) is None, "empty, missing, all-zero and short data are refused")
bad = bytearray(base("x", [uhd30], 2) + cta([blk(2, [95])])); bad[128+4] = 0x5F  # says 31 bytes, block ends sooner; a second extension is promised but missing
try: e = vw.parse_edid(bytes(bad)); check(e is not None, "a damaged extension doesn't stop the reader")
except Exception as x: check(False, f"a damaged extension raised {x!r}")
import random; random.seed(1)
try:
    for _ in range(3000):
        r = bytearray(random.randbytes(random.choice([128, 256, 300, 384]))); r[:8] = b"\x00\xff\xff\xff\xff\xff\xff\x00"; vw.parse_edid(bytes(r))
    check(True, "3000 random blocks: no crash")
except Exception as x: check(False, f"random data raised {x!r}")
if os.name == "nt":
    try:
        screens = vw.enumerate_displays()
        for d in screens:
            print("     ", {k: (v if k != "edid" else {x: y for x, y in v.items() if x != "hex"}) for k, v in d.items()})
        check(all(d.get("device") and d.get("width") and d.get("height") for d in screens), f"this machine's {len(screens)} screen(s) are listed with their size")
        check(all(isinstance(d.get("hz", 0), int) and isinstance(d.get("rates", []), list) for d in screens), "refresh rates, where read, are numbers")
        again = vw.enumerate_displays()
        check([d["device"] for d in again] == [d["device"] for d in screens], "a second listing (from the cache) gives the same screens")
    except Exception as x:
        check(False, f"listing this machine's screens raised {x!r}")
else:
    check(vw.enumerate_displays() == [], "off Windows the screen list is still empty")
print("ALL OK" if ok else "FAILED"); sys.exit(0 if ok else 1)
