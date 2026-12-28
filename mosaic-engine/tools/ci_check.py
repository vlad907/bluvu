#!/usr/bin/env python3
"""End-to-end check of a built engine, used by CI (Windows/WARP) and locally.

Runs the engine on a frozen test pattern and checks real pixels:
  - every output's corner markers have the right colours in the right corners
  - a 90-degree output has its corners rotated clockwise
  - a free angle tilts the sampled region about its centre
  - PATCHing an output's crop over the REST API changes what it renders
  - a half-transparent source blends over the one below it
  - scenes recall, and crossfade when asked to
  - the wall tool generates outputs with bezel gaps and resizes the canvas
  - wall groups: a second (1x1) group, moving it, deleting it with its outputs
  - group presets: save, clear, recall with a crossfade limited to the group
  - image sources, the signal-loss fallback image, and layout history / restore
  - a video file: plays, pauses, restarts and loops (skipped where Media Foundation is missing)
  - endpoints: check-in, assignment and status of a receiving PC
  - a celebration: sweeps over every output, lands its word, and leaves the picture as it was
  - every rendered frame reached every output (no partial frames)
  - an NDI stream that can't start at first keeps trying, and comes up by itself

    python tools/ci_check.py [--engine PATH] [--out DIR]

Set MOSAIC_SOFTWARE_GPU=1 to run on WARP (no GPU needed). Exits non-zero on failure.
"""
import argparse, json, os, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)
default_engine = os.path.join(root, "build", "Release", "mosaic_engine.exe") if os.name == "nt" else os.path.join(root, "build", "mosaic_engine")
ap = argparse.ArgumentParser()
ap.add_argument("--engine", default=default_engine)
ap.add_argument("--out", default="ci-out")
ap.add_argument("--port", type=int, default=8098)
args = ap.parse_args()
os.makedirs(args.out, exist_ok=True)
BASE = f"http://127.0.0.1:{args.port}"

RED, GREEN, BLUE, WHITE = (255, 0, 0), (0, 255, 0), (26, 89, 255), (255, 255, 255)

def out(i, crop, **kw):
    o = {"id": f"out-{i}", "name": f"Out {i}", "width": 1920, "height": 1080,
         "crop": dict(zip("xywh", crop)), "pixelFormat": "uyvy"}
    o.update(kw)
    return o

layout = {
    "id": "ci", "name": "CI check", "frameRate": float(os.environ.get("MOSAIC_CI_FPS", 60)),  # MOSAIC_CI_FPS=8: like the CI runner
    "canvas": {"width": 3840, "height": 2160, "background": [0, 0, 0, 1]},
    "sources": [{"id": "pattern", "type": "test_pattern", "animated": False,
                 "rect": {"x": 0, "y": 0, "w": 3840, "h": 2160}}],
    "outputs": [
        out(1, (0, 0, 1920, 1080)),
        out(2, (1920, 0, 1920, 1080)),
        out(3, (0, 1080, 1920, 1080), pixelFormat="bgra"),
        out(4, (1920, 1080, 1920, 1080)),
        # tile 1 rotated 90 clockwise, scaled to fit a 1920x1080 output
        out(5, (0, 0, 1920, 1080), rotation=90, scaleMode="stretch"),
    ],
}

failures = []
def check(cond, msg):
    print(("  ok   " if cond else "  FAIL ") + msg, flush=True)
    if not cond:
        failures.append(msg)
        if os.environ.get("GITHUB_ACTIONS"):  # an annotation on the run: readable without opening the log
            print("::error title=ci_check::" + msg.replace("%", "%25").replace("\n", " "), flush=True)

def frame_id(canvas=None):
    return json.loads(get("/api/metrics", canvas=canvas)[1])["engine"]["frameId"]

def pause(seconds, frames=12):
    """Waits `seconds`, and until the engine has rendered `frames` more frames: a change made just
    before has then reached the frames the checks look at, however slow the machine (the CI
    runner renders in software at a few frames a second)."""
    t0, f0 = time.time(), frame_id()
    time.sleep(seconds)
    while frame_id() < f0 + frames and time.time() - t0 < seconds + 30:
        time.sleep(0.1)

def wait_for(fn, timeout=20, every=0.25):
    """Polls fn() until it returns something true (returned), or the last value after `timeout`."""
    end = time.time() + timeout
    while True:
        v = fn()
        if v or time.time() > end:
            return v
        time.sleep(every)

def get(path, timeout=10, canvas=None):
    req = urllib.request.Request(BASE + path, headers={"X-Mosaic-Canvas": canvas} if canvas else {})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.headers, r.read()

def call(method, path, body=None, canvas=None):
    data = json.dumps(body).encode() if body is not None else b"{}"
    headers = {"Content-Type": "application/json"}
    if canvas:
        headers["X-Mosaic-Canvas"] = canvas
    req = urllib.request.Request(BASE + path, method=method, data=data, headers=headers)
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.loads(r.read() or b"null")

def frame(oid, canvas=None):
    for _ in range(30):  # WARP can be slow to produce the first frames
        try:
            h, body = get(f"/api/outputs/{oid}/frame.bgra", canvas=canvas)
            return int(h["X-Width"]), int(h["X-Height"]), body
        except Exception:
            time.sleep(0.5)
    raise RuntimeError(f"no frame from {oid}")

def pixel(img, x, y):
    w, _, data = img
    i = (y * w + x) * 4
    return data[i + 2], data[i + 1], data[i]  # BGRA -> RGB

def close(a, b, tol=48):
    return all(abs(p - q) <= tol for p, q in zip(a, b))

def png_bytes(w, h, rgb):
    """A small solid-colour PNG, written by hand (no imaging library needed)."""
    import struct, zlib
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    rows = b"".join(b"\x00" + bytes(rgb) * w for _ in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))

def corners(img):
    w, h, _ = img
    m = 60  # centre of the 96 px markers inset 12 px
    return {"TL": pixel(img, m, m), "TR": pixel(img, w - m, m), "BL": pixel(img, m, h - m), "BR": pixel(img, w - m, h - m)}

with tempfile.TemporaryDirectory() as tmp:
    os.makedirs(f"{tmp}/layouts")
    json.dump(layout, open(f"{tmp}/layouts/ci.json", "w"))
    log = open(os.path.join(args.out, "engine.log"), "w")
    # Downloads from a YouTube link are done by yt-dlp; here a stand-in that prints what it prints
    # and writes a file where it would (tools/fake_ytdlp.py), so nothing is fetched from anywhere.
    quote = (lambda s: f'"{s}"') if os.name == "nt" else (lambda s: "'" + s + "'")
    fake_env = dict(os.environ, MOSAIC_ROLLOUT_PROOF_S="1", MOSAIC_YTDLP=f"{quote(sys.executable)} {quote(os.path.join(here, 'fake_ytdlp.py'))}", FAKE_CLIP=os.path.join(here, "test-clip.mp4"))
    proc = subprocess.Popen([args.engine, "--data", f"{tmp}/data", "--layouts", f"{tmp}/layouts", "--layout", "ci",
                             "--port", str(args.port), "--ui", os.path.join(root, "ui", "dist")], stderr=log, stdout=log, env=fake_env)
    try:
        for _ in range(60):
            try:
                get("/api/health", timeout=2)
                break
            except Exception:
                time.sleep(0.5)
        print("engine:", flush=True)
        pause(3)
        m = json.loads(get("/api/metrics")[1])
        e = m["engine"]
        print(f"  {e['backend']} on {e['device']}, {e['renderFps']:.1f} fps", flush=True)

        print("corner markers (orientation and crop):", flush=True)
        expected = {"TL": RED, "TR": GREEN, "BL": BLUE, "BR": WHITE}
        for i in (1, 2, 3, 4):
            img = frame(f"out-{i}")
            check(img[0] == 1920 and img[1] == 1080, f"out-{i} is 1920x1080 (got {img[0]}x{img[1]})")
            c = corners(img)
            for k, want in expected.items():
                check(close(c[k], want), f"out-{i} {k} marker {c[k]} ~ {want}")

        print("rotation 90 clockwise:", flush=True)
        c = corners(frame("out-5"))
        # Clockwise: the source's bottom-left becomes the top-left, top-left becomes top-right.
        for k, want in {"TL": BLUE, "TR": RED, "BR": GREEN, "BL": WHITE}.items():
            check(close(c[k], want), f"out-5 {k} marker {c[k]} ~ {want}")

        print("free angle (tilted panels):", flush=True)
        centre = (960, 540)
        straight = pixel(frame("out-1"), *centre)
        call("PATCH", "/api/outputs/out-1", {"angle": 180})
        pause(1.0)
        c = corners(frame("out-1"))
        for k, want in {"TL": WHITE, "TR": BLUE, "BL": GREEN, "BR": RED}.items():
            check(close(c[k], want), f"angle 180: out-1 {k} marker {c[k]} ~ {want}")
        call("PATCH", "/api/outputs/out-1", {"angle": 12.5})
        pause(1.0)
        img = frame("out-1")
        check(close(pixel(img, *centre), straight, 30), f"angle 12.5: centre pixel stays {pixel(img, *centre)} ~ {straight}")
        check(not close(pixel(img, 60, 60), RED, 48), "angle 12.5: the corner marker moved away from the corner")
        call("PATCH", "/api/outputs/out-1", {"angle": 0})
        pause(1.0)

        print("live crop change over REST:", flush=True)
        probe = [(330, 330), (1500, 330), (330, 800), (1500, 800)]  # inside grid cells: the tile's own colour
        before = [pixel(frame("out-1"), x, y) for x, y in probe]
        target = [pixel(frame("out-2"), x, y) for x, y in probe]
        check(any(not close(a, b, 10) for a, b in zip(before, target)), "out-1 and out-2 differ before the change")
        req = urllib.request.Request(BASE + "/api/outputs/out-1", method="PATCH",
                                     data=json.dumps({"crop": {"x": 1920, "y": 0}}).encode(),
                                     headers={"Content-Type": "application/json"})
        urllib.request.urlopen(req, timeout=10).read()
        pause(1.5)
        after = [pixel(frame("out-1"), x, y) for x, y in probe]
        check(all(close(a, b, 10) for a, b in zip(after, target)), f"out-1 now matches out-2 {after} ~ {target}")

        print("enlarged pictures are filtered bicubically:", flush=True)
        def edges(img):  # how hard the picture's edges are: mean step between neighbours along some rows (green)
            w, h, data = img
            total = 0
            for y in range(10, h, 20):
                g = data[y * w * 4 + 1:(y + 1) * w * 4:4]
                total += sum(abs(p - q) for p, q in zip(g, g[1:]))
            return total / (len(range(10, h, 20)) * (w - 1))
        whole = call("GET", "/api/outputs")["outputs"][0]["crop"]
        call("PATCH", "/api/outputs/out-1", {"crop": {"x": 1920, "y": 0, "w": 480, "h": 270}})  # shown 4x its size
        pause(1.0)
        sharp = frame("out-1")
        call("PATCH", "/api/outputs/out-1", {"smooth": True})
        pause(1.0)
        plain = frame("out-1")
        check(edges(sharp) > edges(plain) * 1.05, f"edges are harder than with bilinear ({edges(sharp):.2f} against {edges(plain):.2f})")
        flat = (1320, 760)  # the middle of a grid cell (330, 190 in the crop): one colour, which neither filter may change
        check(close(pixel(sharp, *flat), pixel(plain, *flat), 2), f"a flat area keeps its colour ({pixel(sharp, *flat)} ~ {pixel(plain, *flat)})")
        call("PATCH", "/api/outputs/out-1", {"smooth": False, "crop": whole})
        pause(1.0)
        back = [pixel(frame("out-1"), x, y) for x, y in probe]
        check(all(close(a, b, 10) for a, b in zip(back, target)), "and the output is as before at its own size")

        print("source opacity (alpha blending):", flush=True)
        spot = (330, 330)
        base = pixel(frame("out-1"), *spot)
        red = call("POST", "/api/sources", {"name": "red", "type": "solid", "color": [1, 0, 0, 1], "opacity": 0.5})
        pause(1.0)
        got = pixel(frame("out-1"), *spot)
        want = tuple(round(0.5 * a + 0.5 * b) for a, b in zip(base, (255, 0, 0)))
        check(close(got, want, 12), f"50% red over the pattern {got} ~ {want}")
        call("DELETE", f"/api/sources/{red['id']}")

        # A 600 x 300 layer gets 3-pixel dots: the tag is 33 high, 6 in from the layer's corner,
        # its text 6 further in. out-3 (BGRA, exact colours) shows the canvas from y = 1080.
        print("layer titles:", flush=True)
        tagged = call("POST", "/api/sources", {"name": "TV1 (some box)", "type": "solid", "color": [0, 1, 0, 1],
                                               "rect": {"x": 300, "y": 1380, "w": 600, "h": 300}, "title": True})
        pause(1.0)
        img = frame("out-3")
        tag_width = lambda im: next(x for x in range(306, 900) if close(pixel(im, x, 320), (0, 255, 0), 12)) - 306
        check(close(pixel(img, 318, 313), (255, 255, 255), 12), f"the title's text is white {pixel(img, 318, 313)}")
        check(close(pixel(img, 308, 336), (0, 55, 0), 12), f"on a dark, see-through box {pixel(img, 308, 336)}")
        check(close(pixel(img, 500, 450), (0, 255, 0), 12), "and the rest of the layer is untouched")
        check(tag_width(img) == 63, f"it says the name up to the bracket: 3 letters, {tag_width(img)} px wide (63)")
        saved = next(x for x in call("GET", "/api/layout")["sources"] if x["id"] == tagged["id"])
        check(saved.get("title") is True, "the layout remembers the title is on")
        call("PATCH", f"/api/sources/{tagged['id']}", {"titleText": "CABLE 12"})
        pause(1.0)
        img = frame("out-3")
        check(tag_width(img) == 153, f"its own text replaces the name: 8 letters, {tag_width(img)} px wide (153)")
        call("PATCH", f"/api/sources/{tagged['id']}", {"title": False})
        pause(1.0)
        check(close(pixel(frame("out-3"), 318, 313), (0, 255, 0), 12), "switched off, the title is gone")
        call("DELETE", f"/api/sources/{tagged['id']}")

        print("display outputs remember their monitor:", flush=True)
        o = call("PATCH", "/api/outputs/out-4", {"display": "\\\\.\\DISPLAY9", "displayId": "model-and-port"})
        check(o.get("displayId") == "model-and-port", "an output keeps the monitor chosen for it")
        o = call("PATCH", "/api/outputs/out-4", {"name": "Out 4"})
        check(o.get("displayId") == "model-and-port", "through other changes")
        o = call("PATCH", "/api/outputs/out-4", {"display": "\\\\.\\DISPLAY6"})
        check(not o.get("displayId"), "and forgets it when another display is chosen by name (learnt again when it opens)")
        o = call("PATCH", "/api/outputs/out-4", {"display": ""})
        check(not o.get("display") and not o.get("displayId"), "back to an NDI stream")
        pause(1.0)

        print("sound outputs, mono on one output of a device:", flush=True)
        lay = call("GET", "/api/layout")
        lay["audioOutputs"] = [{"id": "zone-1", "name": "Zone 1", "source": "BOX (one)", "device": "", "channelPair": 0, "monoChannel": 3}]
        call("PUT", "/api/layout", lay)
        kept = call("GET", "/api/layout").get("audioOutputs", [])
        check(len(kept) == 1 and kept[0].get("monoChannel") == 3, f"the layout keeps 'mono on output 3' ({kept[0].get('monoChannel') if kept else None})")
        check(isinstance(call("GET", "/api/audio").get("outputs"), list), "and the sound status still answers")
        lay = call("GET", "/api/layout")
        lay["audioOutputs"] = []
        call("PUT", "/api/layout", lay)

        print("scenes:", flush=True)
        call("POST", "/api/scenes", {"name": "pattern only"})
        call("POST", "/api/sources", {"name": "blue", "type": "solid", "color": [0, 0, 1, 1]})
        call("POST", "/api/scenes", {"name": "all blue"})
        pause(1.0)
        check(close(pixel(frame("out-1"), *spot), (0, 0, 255), 12), "blue source covers the canvas")
        call("POST", "/api/scenes/pattern-only/recall")
        pause(1.0)
        check(close(pixel(frame("out-1"), *spot), base, 12), "recalling 'pattern only' restores the pattern")
        def mix_seen(oid, a, b, seconds):
            """True if, during the next `seconds`, the output shows a colour between a and b."""
            last = [None]
            def look():
                last[0] = pixel(frame(oid), *spot)
                return not close(last[0], a, 20) and not close(last[0], b, 20)
            return wait_for(look, timeout=seconds, every=0.1), last[0]
        call("POST", "/api/scenes/all-blue/recall", {"transitionMs": 4000})
        seen, mid = mix_seen("out-1", base, (0, 0, 255), 4.0)
        check(seen, f"mid-crossfade is a mix {mid}")
        check(wait_for(lambda: close(pixel(frame("out-1"), *spot), (0, 0, 255), 12), timeout=15), "crossfade ends on the new scene")
        call("POST", "/api/scenes/pattern-only/recall")

        print("celebration across every screen:", flush=True)
        pause(1.0)
        # "at" holds it still. 0.3 s in it is night on every screen; at 0.7 s the lights are on in the first half.
        # It is one picture over all four (out-1 and out-2 above, out-3 and out-4 below).
        far = (1800, 1000)
        before_far = pixel(frame("out-4"), *far)
        def light(oid):
            """How bright the output is on average, 0 to 255 (out-1 has a colour correction from before, so not that one)."""
            img = frame(oid)
            return sum(sum(pixel(img, x, y)) for x in range(60, 1900, 80) for y in range(40, 1060, 60)) / (23 * 17 * 3)
        st = call("POST", "/api/celebrate", {"name": "TEAM", "color": "#00c000", "ball": False, "at": 0.3})
        check(st.get("started") and st.get("screens") == 4, f"it starts on the canvas's four screens ({st})")
        pause(1.0)
        check(light("out-3") < 4 and light("out-4") < 4, f"night falls ({light('out-3'):.0f}, {light('out-4'):.0f})")
        call("POST", "/api/celebrate", {"color": "#00c000", "ball": False, "at": 0.7})
        pause(1.0)
        from_left = light("out-2")
        call("POST", "/api/celebrate", {"color": "#00c000", "ball": False, "direction": "left", "at": 0.7})
        pause(1.0)
        from_right = light("out-2")
        check(from_right > from_left + 10, f"the lights strike from the left, or from the right (top right screen: {from_left:.0f}, {from_right:.0f})")
        call("POST", "/api/celebrate", {"color": "#00c000", "ball": False, "at": 1.8})
        pause(1.0)
        big = light("out-4")
        check(big > 60, f"the giant letters go by ({big:.0f})")
        call("POST", "/api/celebrate", {"color": "#00c000", "ball": False, "at": 4.4})
        pause(1.0)
        def bright(img, y):
            return sum(min(pixel(img, x, y)) > 150 for x in range(100, 1720, 5))
        img = frame("out-4")
        above, below = bright(frame("out-2"), 980), bright(img, 250)
        check(above > 40 and below > 40, f"one word stands across the screens ({above} and {below} of 324 points are bright, above and below the seam)")
        r_, g_, b_ = (sum(pixel(img, x, 1000)[k] for x in range(100, 1900, 50)) for k in range(3))
        check(g_ > 1.5 * r_ and g_ > 1.5 * b_, f"in smoke of the team's colour ({r_ // 36}, {g_ // 36}, {b_ // 36})")
        call("POST", "/api/celebrate", {"word": "BIG WIN", "at": 4.4})
        pause(1.0)
        white = bright(frame("out-4"), 250)
        check(white > 40, f"so does a word of the venue's own ({white})")
        check(call("DELETE", "/api/celebrate") == {"active": False, "startsInMs": 0, "endsInMs": 0}, "it can be stopped")
        pause(1.0)
        check(close(pixel(frame("out-1"), *spot), base, 12) and close(pixel(frame("out-4"), *far), before_far, 12), "and the picture is as before")
        call("PUT", "/api/security", {"editorPin": "4321"})
        st = call("POST", "/api/celebrate", {"seconds": 4})
        check(st.get("started") is True, "this PC may start one without the PIN")
        try:
            call("POST", "/api/walls/none/clear")
            check(False, "other changes still need it")
        except urllib.error.HTTPError as err:
            check(err.code == 401, f"other changes still need it ({err.code})")
        urllib.request.urlopen(urllib.request.Request(BASE + "/api/security", method="PUT", data=b'{"editorPin": ""}',
                                                      headers={"Content-Type": "application/json", "X-Api-Key": "4321"}), timeout=10).read()
        check(call("POST", "/api/celebrate", {"seconds": 4}).get("started") is False, "a second press while it plays changes nothing")
        check(call("GET", "/api/control")["celebration"]["active"] is True, "control panels see that it plays")
        check(wait_for(lambda: not call("GET", "/api/celebrate")["active"], timeout=8), "and it ends by itself")
        pause(1.0)
        check(close(pixel(frame("out-1"), *spot), base, 12), "leaving the picture as before")

        print("wall tool (bezel gaps):", flush=True)
        lay = call("PUT", "/api/wall", {"cols": 2, "rows": 1, "outputWidth": 1920, "outputHeight": 1080, "gapX": 100, "fitCanvas": True})
        crops = {o["id"]: o["crop"] for o in lay["outputs"]}
        # 3940 wide for the wall; 2160 high because standalone out-3/out-4 sit below it.
        check(lay["canvas"]["width"] == 3940 and lay["canvas"]["height"] == 2160, f"canvas fits the wall and the other outputs ({lay['canvas']['width']}x{lay['canvas']['height']})")
        check(crops["out-1"]["x"] == 0 and crops["out-2"]["x"] == 2020, f"panel 2 starts after the 100 px bezel (x={crops['out-2']['x']})")
        check(all(o["group"] == "wall" for o in lay["outputs"] if o["id"] in ("out-1", "out-2")), "wall outputs are grouped")
        check(len(lay["outputs"]) == 5, f"other outputs kept ({len(lay['outputs'])} outputs)")
        check(lay["sources"][0]["rect"]["w"] == 3940, "full-canvas source follows the new canvas")
        pause(1.5)
        img = frame("out-2")
        check(img[0] == 1920 and img[1] == 1080, "wall output renders")

        print("wall groups:", flush=True)
        lay = call("POST", "/api/walls", {"name": "Double wide", "cols": 1, "rows": 1, "outputWidth": 3840, "outputHeight": 1080, "y": 1080})
        dw = [o for o in lay["outputs"] if o.get("group") == "double-wide"]
        check(len(dw) == 1 and dw[0]["id"] == "double-wide-1" and dw[0]["name"] == "Double wide", f"1x1 group makes one output ({[o['id'] for o in dw]})")
        ndi = [o["ndiName"] for o in lay["outputs"]]
        check(len(set(ndi)) == len(ndi), "every output keeps a unique NDI name")
        check(lay["canvas"]["width"] == 3940 and lay["canvas"]["height"] == 2160, "a new group leaves the canvas alone")
        check(len(lay["walls"]) == 2 and any(o.get("group") == "wall" for o in lay["outputs"]), "the first wall is still there")
        lay = call("POST", "/api/walls/double-wide/move", {"x": 50, "y": 0})
        crop = next(o["crop"] for o in lay["outputs"] if o["id"] == "double-wide-1")
        check(crop["x"] == 50 and crop["y"] == 0 and crop["w"] == 3840, f"moving a group shifts its outputs ({crop})")
        img = frame("double-wide-1")
        check(img[0] == 3840 and img[1] == 1080, "group output renders")
        call("DELETE", "/api/walls/double-wide?outputs=delete")
        lay = json.loads(get("/api/layout")[1])
        check(not any(o.get("group") == "double-wide" for o in lay["outputs"]) and len(lay["walls"]) == 1, "deleting a group removes its outputs")

        print("group presets:", flush=True)
        call("POST", "/api/walls", {"name": "Side", "cols": 1, "rows": 1, "x": 0, "y": 1080})
        pause(1.0)
        side0, other0 = pixel(frame("side-1"), *spot), pixel(frame("out-2"), *spot)
        call("POST", "/api/sources", {"name": "Blue", "type": "solid", "color": [0, 0, 1, 1], "group": "side",
                                      "rect": {"x": 0, "y": 1080, "w": 1920, "h": 1080}})
        saved = call("POST", "/api/walls/side/presets", {"name": "All blue"})
        check(saved["id"] == "all-blue" and saved["sources"][0]["rect"]["y"] == 0, "preset saved relative to the group")
        call("POST", "/api/walls/side/clear")
        pause(1.0)
        check(close(pixel(frame("side-1"), *spot), side0, 12), "clearing the group shows what's under it")
        call("POST", "/api/walls/side/presets/all-blue/recall", {"transitionMs": 4000})
        seen, mid = mix_seen("side-1", side0, (0, 0, 255), 4.0)
        check(seen, f"the group crossfades {mid}")
        check(close(pixel(frame("out-2"), *spot), other0, 12), "outputs outside the group don't fade")
        check(wait_for(lambda: close(pixel(frame("side-1"), *spot), (0, 0, 255), 12), timeout=15), "recalled preset fills the group")
        ctl = json.loads(get("/api/control")[1])
        g = next(x for x in ctl["groups"] if x["id"] == "side")
        check(g["activePreset"] == "all-blue" and [p["id"] for p in g["presets"]] == ["all-blue"], "control summary lists the group's presets")
        lay = call("POST", "/api/walls/side/move", {"x": 2020, "y": 1080})
        rect = next(x["rect"] for x in lay["sources"] if x.get("group") == "side")
        check(rect["x"] == 2020 and rect["y"] == 1080, "group content moves with the group")
        call("DELETE", "/api/walls/side?outputs=delete")

        print("images and signal-loss fallback:", flush=True)
        png = png_bytes(8, 8, (255, 200, 0))
        req = urllib.request.Request(BASE + "/api/media?name=slate.png", method="POST", data=png, headers={"Content-Type": "image/png"})
        with urllib.request.urlopen(req, timeout=10) as r:
            check(json.loads(r.read())["name"] == "slate.png", "image uploaded")
        check(any(f["name"] == "slate.png" for f in json.loads(get("/api/media")[1])["files"]), "image listed")
        img_src = call("POST", "/api/sources", {"name": "Slate", "type": "image", "image": "slate.png", "rect": {"x": 0, "y": 0, "w": 1920, "h": 1080}})
        pause(1.0)
        check(close(pixel(frame("out-1"), *spot), (255, 200, 0), 12), "image source draws")
        call("DELETE", f"/api/sources/{img_src['id']}")
        call("PUT", "/api/layout", {"fallbackImage": "slate.png"})
        ndi_src = call("POST", "/api/sources", {"name": "Gone", "type": "ndi", "ndiName": "NOWHERE (Nothing)", "rect": {"x": 0, "y": 0, "w": 1920, "h": 1080}})
        pause(4.5)
        check(close(pixel(frame("out-1"), *spot), (255, 200, 0), 12), "a stream with no signal shows the fallback image")
        st = next(x for x in json.loads(get("/api/sources")[1])["sources"] if x["id"] == ndi_src["id"])["status"]
        check(st.get("signal") == "lost" and st.get("showing") == "fallback image", f"status reports the lost signal ({st.get('signal')}, {st.get('showing')})")
        call("DELETE", f"/api/sources/{ndi_src['id']}")
        call("PUT", "/api/layout", {"fallbackImage": ""})

        print("video file:", flush=True)
        can_video = False
        clip = open(os.path.join(here, "test-clip.mp4"), "rb").read()  # 1 s red, then 1 s blue (H.264, 30 fps)
        req = urllib.request.Request(BASE + "/api/media?name=clip.mp4", method="POST", data=clip, headers={"Content-Type": "video/mp4"})
        with urllib.request.urlopen(req, timeout=20) as r:
            check(json.loads(r.read())["kind"] == "video", "video uploaded")
        vid = call("POST", "/api/sources", {"name": "Clip", "type": "video", "video": "clip.mp4", "loop": True,
                                            "rect": {"x": 0, "y": 0, "w": 1920, "h": 1080}})
        def vstatus():
            return next(x for x in json.loads(get("/api/sources")[1])["sources"] if x["id"] == vid["id"])["status"]
        # Its own status (not one left from an earlier source with the same id), once it's opened or failed.
        st = wait_for(lambda: (lambda x: x if x.get("type") == "video" and (x.get("video") or x.get("status") not in (None, "", "ok")) else None)(vstatus()), timeout=30) or vstatus()
        print(f"  ..   {st.get('status')} · {st.get('video')}", flush=True)
        if "Media Foundation" in st.get("status", "") or "no decoder" in st.get("status", ""):
            print("  skip this machine can't decode H.264 (no Media Foundation): video checks skipped", flush=True)
        else:
            check(st.get("video", {}).get("codec") == "H.264" and st["video"]["width"] == 320, "video opened (H.264, 320x180)")
            can_video = True
            shows = lambda rgb: close(pixel(frame("out-1"), *spot), rgb, 40)
            # A GPU that can't convert decoded frames makes the engine decode on the CPU instead.
            wait_for(lambda: vstatus().get("status") in ("playing", "paused") and frame_id() and shows((255, 0, 0)) or shows((0, 0, 255)), timeout=20)
            print(f"  ..   {vstatus().get('status')} · decoder: {vstatus().get('video', {}).get('decoder')}", flush=True)
            call("POST", f"/api/sources/{vid['id']}/restart", {})
            check(wait_for(lambda: shows((255, 0, 0)), timeout=0.9, every=0.05), f"plays the first second (red) {pixel(frame('out-1'), *spot)}")
            check(wait_for(lambda: shows((0, 0, 255)), timeout=6, every=0.05), f"then the next (blue) {pixel(frame('out-1'), *spot)}")
            call("PATCH", f"/api/sources/{vid['id']}", {"playing": False})
            wait_for(lambda: vstatus()["status"] == "paused", timeout=15)
            pause(0.3)
            held = pixel(frame("out-1"), *spot)
            pause(1.2)
            after = pixel(frame("out-1"), *spot)
            check(close(after, held, 12) and vstatus()["status"] == "paused", f"pausing holds the picture ({held} -> {after}, {vstatus()['status']})")
            call("PATCH", f"/api/sources/{vid['id']}", {"playing": True})
            call("POST", f"/api/sources/{vid['id']}/restart", {})
            check(wait_for(lambda: shows((255, 0, 0)), timeout=0.9, every=0.05), "restart goes back to the first frame (red)")
            time.sleep(2.2)
            check(wait_for(lambda: vstatus()["status"] == "playing", timeout=10), "it loops (still playing after the end)")
            # Switched off, a video isn't decoded (an 8K file would use the CPU for nothing): its position holds.
            call("PATCH", f"/api/sources/{vid['id']}", {"enabled": False})
            check(wait_for(lambda: vstatus()["status"] == "off (not decoding)", timeout=10), f"switched off, it stops decoding ({vstatus()['status']})")
            pos = vstatus()["video"]["positionS"]
            time.sleep(1.5)
            st = vstatus()
            check(abs(st["video"]["positionS"] - pos) < 0.01 and st["video"]["decodeFps"] == 0, f"and its position holds ({pos:.2f} -> {st['video']['positionS']:.2f} s)")
            call("PATCH", f"/api/sources/{vid['id']}", {"enabled": True})
            check(wait_for(lambda: vstatus()["status"] == "playing", timeout=10), "switched on again, it plays on")
            if sys.platform == "win32":  # Media Foundation only knows which decoder it got once a frame is out
                decoder = wait_for(lambda: vstatus()["video"].get("decoder"), timeout=10)
                check(bool(decoder), f"the status names the decoder it got ({decoder})")
        call("DELETE", f"/api/sources/{vid['id']}")

        # A standalone output made a group of its own (POST /api/outputs/{id}/group), so a control
        # system can give that one screen a stream. The output here is a small tilted patch of the
        # canvas sent as a much larger picture, like a venue's side screens.
        print("an output as a group of its own:", flush=True)
        def side_of(l=None):
            l = l or json.loads(get("/api/layout")[1])
            return next((o for o in l["outputs"] if o["id"] == "side"), None)
        call("POST", "/api/outputs", {"id": "side", "name": "Side screen", "ndiName": "CI_Side", "width": 1280, "height": 720, "pixelFormat": "bgra",
                                      "crop": {"x": 2000, "y": 200, "w": 400, "h": 225}, "angle": 30})
        before = side_of()
        # The stand-in a control system used before: a plain 1 x 1 group over the same patch, with its own output.
        call("POST", "/api/walls", {"id": "bv-side", "name": "Stand-in", "cols": 1, "rows": 1, "outputWidth": 400, "outputHeight": 226, "x": 2000, "y": 200, "fitCanvas": False})
        check(any(o["id"] == "bv-side-1" for o in json.loads(get("/api/layout")[1])["outputs"]), "(a stand-in group with its own generated output is there first)")
        made = call("POST", "/api/outputs/side/group", {"name": "Side"})
        lay = json.loads(get("/api/layout")[1])
        after = side_of(lay)
        same = {k: (before.get(k), after.get(k)) for k in ("id", "ndiName", "width", "height", "crop", "angle", "rotation", "pixelFormat", "enabled") if before.get(k) != after.get(k)}
        check(not same and after.get("group") == "side", f"the output keeps its id, NDI name, size, crop and tilt, and now belongs to the group {same or ''}")
        wall = next((w for w in lay["walls"] if w["id"] == "side"), {})
        check(wall.get("output") == "side" and (wall.get("x"), wall.get("y"), wall.get("areaWidth"), wall.get("areaHeight")) == (2000, 200, 400, 225) and made["group"]["id"] == "side",
              "the group is the output's patch of the canvas, not its resolution")
        check(not any(w["id"] == "bv-side" for w in lay["walls"]) and not any(o["id"] == "bv-side-1" for o in lay["outputs"]), "the stand-in group and its output are gone")
        ctl = next((g for g in json.loads(get("/api/control")[1])["groups"] if g["id"] == "side"), None)
        check(ctl is not None and ctl["on"] is False and {"full", "two", "quad"} <= {a["id"] for a in ctl["arrangements"]} and ctl.get("output") == "side" and (ctl["width"], ctl["height"]) == (400, 225),
              "it is in the control API like any group, with its arrangements")
        check(call("POST", "/api/outputs/side/group", {})["group"]["id"] == "side", "asking again is fine (it already is one)")
        # PUT /api/walls/{id} (which regenerates a grid group's outputs) leaves this one's output alone.
        call("PUT", "/api/walls/side", {"cols": 2, "rows": 2, "outputWidth": 640, "outputHeight": 360, "x": 0, "y": 0})
        check({k: side_of().get(k) for k in ("width", "height", "crop", "angle")} == {k: before.get(k) for k in ("width", "height", "crop", "angle")} and len(json.loads(get("/api/layout")[1])["outputs"]) == len(lay["outputs"]),
              "regenerating the group changes nothing about the output and makes no others")
        call("POST", "/api/walls/side/show", {"ndiName": "CI (Nothing)"})
        ctl = next(g for g in json.loads(get("/api/control")[1])["groups"] if g["id"] == "side")
        check(ctl["on"] and ctl["arrangement"] == "full" and ctl["slots"][0]["ndiName"] == "CI (Nothing)", "a stream can be shown on it")
        if can_video:
            # One stream on it: the screen gets the stream itself, upright and whole, at its own
            # resolution. Through its tilted patch of the canvas its corners would show the pattern around it.
            call("POST", "/api/walls/side/slots/1", {"video": "clip.mp4"})
            spots = [(40, 40), (1240, 40), (40, 680), (1240, 680), (640, 360)]
            flat = lambda img: all(close(pixel(img, *p), pixel(img, 640, 360), 40) for p in spots) and (close(pixel(img, 640, 360), (255, 0, 0), 60) or close(pixel(img, 640, 360), (0, 0, 255), 60))
            check(wait_for(lambda: flat(frame("side")), timeout=20), f"one stream fills the tilted screen upright, corner to corner {[pixel(frame('side'), *p) for p in spots]}")
            # A portrait screen (the output turned 90): a 16:9 stream fills it (cut, not stretched), or with fit shows whole between black bars.
            call("PATCH", "/api/outputs/side", {"rotation": 90, "angle": 0})
            check(wait_for(lambda: flat(frame("side")), timeout=10), "on a portrait screen it fills the screen too")
            call("PATCH", "/api/walls/side", {"fit": "fit"})
            def barred():
                img = frame("side")
                mid = pixel(img, 640, 360)
                return (close(mid, (255, 0, 0), 60) or close(mid, (0, 0, 255), 60)) and close(pixel(img, 60, 360), (0, 0, 0), 40) and close(pixel(img, 1220, 360), (0, 0, 0), 40) and close(pixel(img, 640, 30), mid, 40)
            check(wait_for(barred, timeout=10), f"with fit, the whole picture is there between black bars {[pixel(frame('side'), *p) for p in [(60, 360), (640, 360), (1220, 360)]]}")
            check(next(g for g in json.loads(get("/api/control")[1])["groups"] if g["id"] == "side")["fit"] == "fit", "and the control API says so")
        # The output's crop moves: the group and what it shows move with it.
        call("PATCH", "/api/outputs/side", {"crop": {"x": 100, "y": 1200, "w": 800, "h": 450}})
        lay = json.loads(get("/api/layout")[1])
        wall = next(w for w in lay["walls"] if w["id"] == "side")
        slot = next(x for x in lay["sources"] if x.get("group") == "side")
        check((wall["x"], wall["y"], wall["areaWidth"], wall["areaHeight"]) == (100, 1200, 800, 450) and slot["rect"] == {"x": 100, "y": 1200, "w": 800, "h": 450},
              f"moving the output's crop moves the group and its stream with it ({slot['rect']})")
        kept = side_of(lay)
        call("DELETE", "/api/walls/side?outputs=delete")
        lay = json.loads(get("/api/layout")[1])
        back = side_of(lay)
        check(back is not None and "group" not in back and {k: back.get(k) for k in ("ndiName", "width", "height", "crop")} == {k: kept.get(k) for k in ("ndiName", "width", "height", "crop")}
              and not any(w["id"] == "side" for w in lay["walls"]) and not any(x.get("group") == "side" for x in lay["sources"]),
              "deleting the group leaves the output as a standalone output again, even when asked to delete its outputs")
        call("DELETE", "/api/outputs/side")
        call("DELETE", "/api/media/clip.mp4")

        # Arrangements: a group's area divided into slots with one stream each, switched from a
        # control system (Blue Vue). The streams here don't exist; only where they go is checked.
        print("arrangements and slots:", flush=True)
        call("POST", "/api/walls", {"name": "Ultra", "cols": 1, "rows": 1, "outputWidth": 3840, "outputHeight": 1080, "x": 0, "y": 1080})
        def group(gid="ultra"):
            return next(x for x in json.loads(get("/api/control")[1])["groups"] if x["id"] == gid)
        def group_sources(gid="ultra"):
            return [x for x in json.loads(get("/api/layout")[1])["sources"] if x.get("group") == gid]
        g = group()
        check([(a["id"], a["slots"]) for a in g["arrangements"]] == [("full", 1), ("two", 2), ("quad", 4), ("five", 5)] and not g["on"] and g["slots"] == [],
              f"a group lists its arrangements, and starts with no content ({[(a['id'], a['slots']) for a in g['arrangements']]})")
        cams = [f"PC (Cam {i})" for i in range(1, 6)]
        r = call("POST", "/api/walls/ultra/arrange", {"arrangement": "five", "streams": cams})
        g = group()
        check(r["arrangement"] == "five" and g["on"] and [x["ndiName"] for x in g["slots"]] == cams and g["slots"][0]["name"] == "Main",
              "five streams: a main one and two each side")
        rects = {x["slot"]: (x["rect"]["x"], x["rect"]["y"], x["rect"]["w"], x["rect"]["h"]) for x in group_sources()}
        check(rects == {1: (960, 1080, 1920, 1080), 2: (0, 1080, 960, 540), 3: (0, 1620, 960, 540), 4: (2880, 1080, 960, 540), 5: (2880, 1620, 960, 540)},
              f"on a 32:9 group the main picture and the four small ones are all 16:9 ({rects})")
        call("POST", "/api/walls/ultra/slots/3", {"ndiName": "PC (Replay)"})
        g = group()
        check([x["ndiName"] for x in g["slots"]] == cams[:2] + ["PC (Replay)"] + cams[3:], "one slot changes, the others carry on")
        call("POST", "/api/walls/ultra/slots/5", {})
        g = group()
        check(g["slots"][4]["signal"] == "empty" and g["slots"][4]["ndiName"] == "" and len(group_sources()) == 4, "a slot can be emptied")
        call("POST", "/api/walls/ultra/arrange", {"arrangement": "two"})
        g = group()
        check(g["arrangement"] == "two" and [x["ndiName"] for x in g["slots"]] == cams[:2], "switching arrangement keeps the first slots' streams")
        rects = sorted((x["rect"]["x"], x["rect"]["w"]) for x in group_sources())
        check(rects == [(0, 1920), (1920, 1920)], f"two side by side ({rects})")
        pause(0.5)
        call("POST", "/api/walls/ultra/content", {"on": False})
        g = group()
        check(not g["on"] and g["canRestore"] and not group_sources(), "switched off, the group has no content of its own (it follows what's under it)")
        call("POST", "/api/walls/ultra/content", {"on": True})
        g = group()
        check(g["on"] and g["arrangement"] == "two" and [x["ndiName"] for x in g["slots"]] == cams[:2], "switched on, its arrangement and streams are back")
        call("POST", "/api/walls/ultra/clear")
        call("POST", "/api/walls/ultra/slots/2", {"ndiName": "PC (Late)"})
        g = group()
        check(g["on"] and [x["ndiName"] for x in g["slots"]] == [cams[0], "PC (Late)"], "a slot changed while off switches the group back on with it")
        call("POST", "/api/walls/ultra/show", {"ndiName": "PC (Whole)"})
        g = group()
        check(g["arrangement"] == "full" and [x["ndiName"] for x in g["slots"]] == ["PC (Whole)"], "showing one stream is the arrangement 'full'")
        def refused(path, body):
            try:
                call("POST", path, body)
                return False
            except urllib.error.HTTPError as ex:
                return ex.code == 400
        check(refused("/api/walls/ultra/arrange", {"arrangement": "nine"}) and refused("/api/walls/ultra/slots/2", {"ndiName": "x"})
              and refused("/api/walls/ultra/slots/1", {"playlist": "../x"}), "an unknown arrangement, slot or bad playlist name is refused")
        call("POST", "/api/walls/ultra/arrange", {"arrangement": "quad", "slots": [{"ndiName": cams[0]}, {"playlist": "Loop"}, {}, {"ndiName": cams[3]}]})
        saved = call("POST", "/api/walls/ultra/presets", {"name": "Quad mix"})
        call("POST", "/api/walls/ultra/show", {"ndiName": "PC (Whole)"})
        call("POST", "/api/walls/ultra/presets/quad-mix/recall", {})
        g = group()
        check(g["arrangement"] == "quad" and [x["ndiName"] or x["playlist"] for x in g["slots"]] == [cams[0], "Loop", "", cams[3]] and g["activePreset"] == "quad-mix",
              "a preset brings back the arrangement and what each slot played")
        # Grid groups also offer one stream per panel, laid on the panels (bezel gaps left out).
        g = group("wall")
        check([(a["id"], a["slots"]) for a in g["arrangements"]][:2] == [("full", 1), ("panels", g["displays"])] and g["displays"] > 1,
              f"a group of several panels also offers one stream per panel ({g['displays']} panels)")
        call("POST", "/api/walls/wall/arrange", {"arrangement": "panels", "streams": cams[:g["displays"]]})
        crops = sorted((o["crop"]["x"], o["crop"]["y"], o["crop"]["w"], o["crop"]["h"]) for o in json.loads(get("/api/layout")[1])["outputs"] if o.get("group") == "wall")
        rects = sorted((x["rect"]["x"], x["rect"]["y"], x["rect"]["w"], x["rect"]["h"]) for x in group_sources("wall"))
        check(rects == crops, f"each stream covers exactly its panel ({rects})")
        call("POST", "/api/walls/wall/clear")

        print("background and playlists:", flush=True)
        ctl = json.loads(get("/api/control")[1])
        check(ctl["background"] == {"on": False, "chosen": False, "ndiName": "", "playlist": "", "video": "", "signal": "empty"}, f"no background to start with ({ctl['background']})")
        check(refused("/api/background", {"on": True}), "switching on a background that was never chosen is refused")
        bg = call("POST", "/api/background", {"ndiName": "PC (Ambient)"})
        lay = json.loads(get("/api/layout")[1])
        first = lay["sources"][0]
        check(bg["on"] and bg["ndiName"] == "PC (Ambient)" and first["id"] == "background" and
              (first["rect"]["w"], first["rect"]["h"]) == (lay["canvas"]["width"], lay["canvas"]["height"]), "the background is one stream under everything, covering the canvas")
        bg = call("POST", "/api/background", {"on": False})
        check(not bg["on"] and bg["ndiName"] == "PC (Ambient)" and not json.loads(get("/api/layout")[1])["sources"][0]["enabled"], "switched off, it remembers its stream")
        bg = call("POST", "/api/background", {"on": True})
        check(bg["on"] and bg["ndiName"] == "PC (Ambient)", "and comes back on with it")
        pl = call("POST", "/api/playlists", {"name": "Loop"})
        check(pl["id"] == "Loop" and pl["videos"] == 0, "a playlist is a folder of videos")
        for name in ("b.mp4", "a.mp4"):
            req = urllib.request.Request(BASE + f"/api/media?name={name}&playlist=Loop", method="POST", data=clip, headers={"Content-Type": "video/mp4"})
            urllib.request.urlopen(req, timeout=20).read()
        pls = json.loads(get("/api/playlists")[1])["playlists"]
        check([(p["id"], [f["name"] for f in p["files"]]) for p in pls] == [("Loop", ["a.mp4", "b.mp4"])], f"videos uploaded into it are listed in play order ({pls})")
        check(json.loads(get("/api/control")[1])["playlists"] == [{"id": "Loop", "name": "Loop", "videos": 2}], "control lists the playlists")
        check(not any(f["name"] in ("a.mp4", "b.mp4") for f in json.loads(get("/api/media")[1])["files"]), "and they stay out of the single-file media list")
        bg = call("POST", "/api/background", {"playlist": "Loop"})
        check(bg["on"] and bg["playlist"] == "Loop" and bg["ndiName"] == "", "a playlist can be the background")
        if can_video:
            def playing():
                st = next((x for x in json.loads(get("/api/sources")[1])["sources"] if x["id"] == "background"), {}).get("status") or {}
                return (st.get("video") or {}).get("file", "")
            seen = []
            def step():
                f = playing()
                if f and (not seen or seen[-1] != f):
                    seen.append(f)
                return len(seen) >= 3
            wait_for(step, timeout=25, every=0.1)
            check(seen[:3] == ["Loop/a.mp4", "Loop/b.mp4", "Loop/a.mp4"], f"the playlist plays its videos in order and starts over ({seen})")
            # A video added while it plays joins in.
            req = urllib.request.Request(BASE + "/api/media?name=c.mp4&playlist=Loop", method="POST", data=clip, headers={"Content-Type": "video/mp4"})
            urllib.request.urlopen(req, timeout=20).read()
            check(wait_for(lambda: playing() == "Loop/c.mp4", timeout=25, every=0.1), "a video added to the folder is played too")
            # The same playlist in a slot of a group: its picture is on that part of the wall.
            call("POST", "/api/walls/ultra/arrange", {"arrangement": "two", "slots": [{"playlist": "Loop"}, {}]})
            left = lambda: pixel(frame("ultra-1"), 400, 500)
            check(wait_for(lambda: close(left(), (255, 0, 0), 40) or close(left(), (0, 0, 255), 40), timeout=20, every=0.1), f"a playlist plays in a slot {left()}")
        else:
            print("  skip playlist playback: this machine can't decode the test clip", flush=True)

        print("animated backgrounds:", flush=True)
        fx = json.loads(get("/api/effects")[1])
        ids = [e["id"] for e in fx["effects"]]
        check(len(ids) == len(set(ids)) >= 10 and all(e["code"] and len(e["colors"]) == 3 for e in fx["effects"]), f"they are listed with their code and colours ({len(ids)})")
        check(refused("/api/background", {"effect": "no-such-effect"}), "one that doesn't exist is refused")
        call("POST", "/api/walls/ultra/clear")
        shown = lambda: next((x for x in json.loads(get("/api/sources")[1])["sources"] if x["id"] == "background"), {}).get("status") or {}
        # Only the background on this canvas, so it is what every output shows.
        others = [x["id"] for x in json.loads(get("/api/layout")[1])["sources"] if x["id"] != "background" and x["enabled"]]
        for x in others:
            call("PATCH", f"/api/sources/{x}", {"enabled": False})
        spread = lambda img: (lambda v: max(v) - min(v))([sum(pixel(img, x, y)) for x in range(20, img[0] - 20, 97) for y in range(20, img[1] - 20, 83)])
        slow = []
        for e in ids:
            t0 = time.time()
            bg = call("POST", "/api/background", {"effect": e})
            ready = wait_for(lambda: shown().get("effect") == e and shown().get("status") == "ok", timeout=60, every=0.1)
            slow.append((round(time.time() - t0, 1), e))
            seen = wait_for(lambda: spread(frame("out-3")) > 40, timeout=20)  # the pour starts with an empty glass
            check(bg["effect"]["id"] == e and ready and seen, f"{e} compiles and draws a picture ({shown().get('status')}, {shown().get('width')}x{shown().get('height')})")
            try:  # to look at afterwards (kept with the run); a slow software renderer may not answer in time
                jpg = get("/api/outputs/out-3/snapshot.jpg")[1]
                with open(os.path.join(args.out, f"effect-{e}.jpg"), "wb") as f:
                    f.write(jpg)
            except Exception as ex:
                print(f"  (no snapshot of {e}: {ex})", flush=True)
        print(f"  slowest to get ready: {sorted(slow)[-3:]}", flush=True)
        a = frame("out-3")[2]
        check(wait_for(lambda: frame("out-3")[2] != a, timeout=10), "it moves")
        red = call("POST", "/api/background", {"effect": {"id": "dots", "colors": ["#ff0000", "#ff0000", "#ff0000"]}})
        check(red["effect"]["colors"] == ["#ff0000"] * 3, "colours are kept as given")
        def only_red():
            img = frame("out-3")
            pts = [pixel(img, x, y) for x in range(20, img[0] - 20, 41) for y in range(20, img[1] - 20, 37)]
            return max(p[0] for p in pts) > 120 and max(max(p[1], p[2]) for p in pts) < 24
        check(wait_for(only_red, timeout=20), "and drawn in them")
        dark = lambda: (lambda img: max(max(pixel(img, x, y)) for x in range(20, img[0] - 20, 41) for y in range(20, img[1] - 20, 37)) < 24)(frame("out-3"))
        call("POST", "/api/celebrate", {"ball": False, "at": 0.3})
        check(wait_for(dark, timeout=20), "a celebration covers one")
        call("DELETE", "/api/celebrate")
        check(wait_for(only_red, timeout=20), "and it is back afterwards")
        bg = call("POST", "/api/background", {"effect": {"cycle": ["silk", "liquid", "no-such-effect"], "everyMinutes": 0.2}})
        check(bg["effect"]["id"] == "silk" and bg["effect"]["cycle"] == ["silk", "liquid"], f"several take turns, ones this version doesn't have left out ({bg['effect']})")
        seen, t0 = [], time.time()
        def turn():
            now_on = shown().get("effect")
            if now_on in ("silk", "liquid") and (not seen or seen[-1] != now_on):
                seen.append(now_on)
            return len(seen) >= 3
        wait_for(turn, timeout=60)
        check(seen[:3] in (["silk", "liquid", "silk"], ["liquid", "silk", "liquid"]), f"and one follows the other ({seen}, {time.time() - t0:.0f} s, {shown()})")
        call("POST", "/api/background", {"on": False})
        check(wait_for(lambda: "hidden" in shown().get("status", ""), timeout=10), "switched off, it isn't drawn")
        for x in others:
            call("PATCH", f"/api/sources/{x}", {"enabled": True})

        call("DELETE", "/api/sources/background")
        call("DELETE", "/api/walls/ultra?outputs=delete")
        call("DELETE", "/api/playlists/Loop/a.mp4")
        check([f["name"] for f in json.loads(get("/api/playlists")[1])["playlists"][0]["files"]][:1] == ["b.mp4"], "a video can be removed from a playlist")
        call("DELETE", "/api/playlists/Loop")
        check(json.loads(get("/api/playlists")[1])["playlists"] == [], "and the playlist deleted")

        print("layout history:", flush=True)
        hist = json.loads(get("/api/layouts/ci/history")[1])["history"]
        check(len(hist) >= 1, f"earlier versions are kept ({len(hist)})")
        names_before = [o["name"] for o in json.loads(get("/api/layout")[1])["outputs"]]
        call("POST", f"/api/layouts/ci/history/{hist[-1]['version']}/restore", {})
        restored = json.loads(get("/api/layout")[1])
        check(len(restored["outputs"]) == 5 and not restored["walls"], "restoring the oldest version brings back the original layout")
        check(len(json.loads(get("/api/layouts/ci/history")[1])["history"]) == len(hist) + 1, "the replaced version is kept too")

        print("CPU breakdown:", flush=True)
        cpu = json.loads(get("/api/system/cpu?ms=300")[1])
        check(cpu["cores"] >= 1 and 0 <= cpu["enginePercent"] <= 100, "the engine reports its share of the CPU")
        if sys.platform == "win32":
            # Only threads that were busy in the window are listed, and Windows counts thread time
            # in whole clock ticks, so a lightly loaded canvas thread may not show in 300 ms.
            names = [t["name"] for t in cpu["threads"]]
            check(len(names) >= 1 and all(t["percent"] > 0 for t in cpu["threads"]), f"and which threads use it ({names[:6]})")

        print("a video from a YouTube link:", flush=True)
        def refused(url):
            try:
                call("POST", "/api/media/downloads", {"url": url})
                return False
            except urllib.error.HTTPError as e:
                return e.code == 400
        check(refused("https://example.com/watch?v=aaaaaaaaaaa") and refused("https://youtu.be/abc; echo x") and refused("https://www.youtube.com/watch?v=$(echo x)") and refused(""),
              "a link that isn't a YouTube video is refused, and nothing of it is run")
        job = call("POST", "/api/media/downloads", {"url": "https://www.youtube.com/watch?list=PL1&v=abcDEF_-123&t=4s", "quality": "compatible"})
        check(job["state"] in ("queued", "downloading") and job["url"] == "https://www.youtube.com/watch?v=abcDEF_-123" and job["quality"] == "compatible", "a link is queued by its video id alone")
        bad = call("POST", "/api/media/downloads", {"url": "youtu.be/FAILFAILFAI"})
        jobs = lambda: {j["id"]: j for j in json.loads(get("/api/media/downloads")[1])["jobs"]}
        done = wait_for(lambda: jobs()[job["id"]]["state"] == "done" and jobs()[bad["id"]]["state"] == "failed", timeout=30)
        got = jobs()
        check(done and got[job["id"]]["file"] == "Fake clip [abcDEF_-123].mp4" and got[job["id"]]["title"] == "Fake clip" and got[job["id"]]["percent"] == 100,
              f"it downloads into the media folder, with its title and progress ({got[job['id']]['state']}, {got[job['id']]['file']!r})")
        check(any(f["name"] == "Fake clip [abcDEF_-123].mp4" and f["kind"] == "video" for f in json.loads(get("/api/media")[1])["files"]), "and is there to choose as a video")
        check(got[bad["id"]]["error"] == "[youtube] FAILFAILFAI: Video unavailable", f"one that fails says why ({got[bad['id']]['error']!r})")
        call("DELETE", "/api/media/" + urllib.parse.quote("Fake clip [abcDEF_-123].mp4"))

        print("history and logs:", flush=True)
        hist_page = json.loads(get("/api/system/history")[1])
        check(any("the engine started" in e["text"] for e in hist_page["lines"]) and hist_page["day"] in hist_page["days"], "the history has the engine's start as its first event")
        try:
            get("/api/system/logs?name=..%2Fx")
            refused = False
        except urllib.error.HTTPError as e:
            refused = e.code == 404
        check(isinstance(json.loads(get("/api/system/logs")[1])["logs"], list) and refused, "the PC's logs are listed, and only those can be read")

        print("NDI|HX decoding setting:", flush=True)
        check(json.loads(get("/api/system/ndi")[1])["gpuDecode"] is False, "NDI|HX inputs are decoded on the CPU unless asked otherwise")
        check(call("PUT", "/api/system/ndi", {"gpuDecode": True})["gpuDecode"] is True, "GPU decoding can be switched on")
        check(json.load(open(f"{tmp}/data/engine.json")).get("ndiGpuDecode") is True, "and is kept for the next start (data/engine.json)")
        check(call("PUT", "/api/system/ndi", {"gpuDecode": False})["gpuDecode"] is False, "and off again")
        ndi_set = json.loads(get("/api/system/ndi")[1])
        check(ndi_set.get("evenFrames") is True, "an input's frames are shown one after another unless asked otherwise")
        off = call("PUT", "/api/system/ndi", {"evenFrames": False})
        check(off["evenFrames"] is False and off["gpuDecode"] is False and json.load(open(f"{tmp}/data/engine.json")).get("ndiEvenFrames") is False,
              "that can be switched off by itself, and is kept for the next start")
        check(call("PUT", "/api/system/ndi", {"evenFrames": True})["evenFrames"] is True, "and on again")

        print("endpoints:", flush=True)
        r = call("POST", "/api/endpoints/checkin", {"host": "WALL-PC.example.org", "dashboardPort": 9000, "screens": [], "panels": []})
        check(r["endpoint"] is None, "an unknown PC gets no assignment")
        unassigned = {u["host"]: u for u in json.loads(get("/api/endpoints")[1])["unassigned"]}
        check("WALL-PC.example.org" in unassigned, "it is listed as a PC to set up")
        check(unassigned.get("WALL-PC.example.org", {}).get("dashboardPort") == 9000, "with the port of its dashboard, for the editor's link")
        call("POST", "/api/endpoints", {"name": "Spare PC", "host": "spare-pc", "displays": [{"output": "out-1"}]})
        spare = next(x for x in json.loads(get("/api/endpoints")[1])["endpoints"] if x["id"] == "spare-pc")
        check(not spare["online"] and spare["lastSeenSecondsAgo"] is None, "an endpoint that never checked in is listed offline")
        call("POST", "/api/endpoints", {"name": "Wall PC", "host": "wall-pc", "displays": [{"output": "out-1"}, {"output": "out-2"}]})
        r = call("POST", "/api/endpoints/checkin", {"host": "WALL-PC.example.org", "screens": [],
                                                    "panels": [{"index": 1, "reachable": True, "playing": "X"}]})
        streams = [d.get("stream", "") for d in r["displays"]]
        check(r["endpoint"]["id"] == "wall-pc" and len(streams) == 2 and streams[0].endswith("(Mosaic_Output_01)"),
              f"its check-in returns its displays ({streams})")
        e = next(x for x in json.loads(get("/api/endpoints")[1])["endpoints"] if x["id"] == "wall-pc")
        check(e["online"] and not e["displays"][0]["ok"], "status shows it online, display 1 playing the wrong stream")
        call("PUT", "/api/endpoints/wall-pc", {"player": "mosaic"})
        plain = lambda: call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})["endpoint"].get("plainScaling")
        check(plain() is False, "a receiver sharpens enlarged pictures unless told otherwise")
        call("PUT", "/api/endpoints/wall-pc", {"plainScaling": True})
        check(plain() is True, "turning sharpening off for an endpoint reaches its PC at the next check-in")
        call("PUT", "/api/endpoints/wall-pc", {"plainScaling": False})
        held = lambda: call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})["endpoint"].get("compensate")
        was = held()
        call("PUT", "/api/endpoints/wall-pc", {"compensate": False})
        off = held()
        saved = [e for e in call("GET", "/api/layout")["endpoints"] if e["id"] == "wall-pc"][0].get("compensate")
        call("PUT", "/api/endpoints/wall-pc", {"compensate": True})
        check(was is True and off is False and saved is False and held() is True,
              f"a PC's hold-back of its sooner screens can be switched off and on again ({was}, {off}, saved {saved}, {held()})")
        check(plain() is False, "and turning it back on")
        slots = [{k: d[k] for k in ("screen", "output")}
                 for e in call("GET", "/api/layout")["endpoints"] if e["id"] == "wall-pc" for d in e["displays"]]
        holds = lambda: [d.get("hold") for d in call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})["displays"]]
        before = holds()
        call("PUT", "/api/endpoints/wall-pc", {"displays": [slots[0], dict(slots[1], hold=1)]})
        by_hand = holds()
        call("PUT", "/api/endpoints/wall-pc", {"displays": slots})
        check(before == [None, None] and by_hand == [None, 1] and holds() == [None, None],
              f"a screen's hold-back set by hand reaches its PC and can be unset ({before}, {by_hand}, {holds()})")
        mode = lambda: call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})["endpoint"].get("ndiReceive")
        check(mode() == "", "a receiver takes its streams as its PC is set unless told otherwise")
        call("PUT", "/api/endpoints/wall-pc", {"ndiReceive": "rudp"})
        check(mode() == "rudp", "an NDI receive mode chosen for an endpoint reaches its PC at the next check-in")
        call("PUT", "/api/endpoints/wall-pc", {"ndiReceive": "carrier pigeon"})
        check(mode() == "", "a mode there isn't leaves the PC as it is set")
        call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": [], "ndi": {"pcMode": "multitcp", "receiverMode": ""}})
        e = next(x for x in json.loads(get("/api/endpoints")[1])["endpoints"] if x["id"] == "wall-pc")
        check(e.get("ndi", {}).get("pcMode") == "multitcp", "and the editor is told how the PC's own NDI settings receive")
        r = call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "panels": [], "receiver": {"spreadMax10s": 0, "alignedRatio": 1.0, "refreshHz": 60,
                                                    "displays": [{"index": 1, "shownFrameId": 1234, "late": 2}]}})
        check(r["endpoint"]["player"] == "mosaic", "the check-in tells the PC to use the Mosaic Receiver")
        e = next(x for x in json.loads(get("/api/endpoints")[1])["endpoints"] if x["id"] == "wall-pc")
        check(e["receiver"]["spreadMax10s"] == 0 and e["displays"][0]["shownFrameId"] == 1234, "the receiver's sync status reaches the editor")
        own = e["displays"][0]["stream"]
        report = lambda wrong, playing: call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": [{"index": 1, "reachable": True, "playing": playing}],
                                             "receiver": {"displays": [{"index": 1, "shownFrameId": 1, "wrongStream": wrong, "reconnects": 0}]}})
        shown = lambda: next(x for x in json.loads(get("/api/endpoints")[1])["endpoints"] if x["id"] == "wall-pc")["displays"][0]
        report("Another_Output", "PC (Another_Output)")
        d = shown()
        check(d["ok"] is False and d["wrongStream"] == "Another_Output", "a screen getting another output's stream isn't reported as playing")
        said = lambda: any("instead of its own stream" in x.get("text", "") for x in json.loads(get("/api/system/history?tail=400")[1])["lines"])
        check(wait_for(lambda: report("Another_Output", "PC (Another_Output)") and said(), timeout=20, every=1), "and the history says which screen, and what it shows")
        report("", own)
        check(shown()["ok"] is True, "back on its own stream, it reads as playing")

        print("a new receiver goes to one PC at a time:", flush=True)
        newest = json.loads(get("/api/receiver/package")[1])["version"]

        def gets(host, has, **more):
            r = call("POST", "/api/endpoints/checkin", dict({"host": host, "screens": [], "panels": [], "receiverVersion": has, "receiver": {"displays": []}}, **more))
            return r["receiverPackage"]["available"]

        if newest:
            check(gets("no-player", "") is True, "a PC with none gets it straight away")
            check(gets("old-dashboard", "old") is False, "a PC that couldn't go back to its old one isn't given a new one")
            check(gets("pc-a", "old", keepsOldReceiver=True) is True, "the first PC gets it")
            check(gets("pc-b", "old", keepsOldReceiver=True) is False, "the second waits")
            gets("pc-a", "old", keepsOldReceiver=True, receiverUpdate="the new player doesn't start on this PC")
            time.sleep(1.2)
            check(gets("pc-b", "old", keepsOldReceiver=True) is False, "still, when the first couldn't run it")
            gets("pc-a", newest, keepsOldReceiver=True)
            check(gets("pc-b", "old", keepsOldReceiver=True) is False, "and until the first has run it a while")
            time.sleep(1.2)
            gets("pc-a", newest, keepsOldReceiver=True)
            check(gets("pc-b", "old", keepsOldReceiver=True) is True, "then it's the second one's turn")
        else:
            print("  (no receiver built beside the engine: skipped)")

        print("switching one screen of a PC off (black), the PC stays on:", flush=True)
        e = call("POST", "/api/endpoints/wall-pc/displays/2/blank", {"on": True})
        check([d.get("blank", False) for d in e["displays"]] == [False, True], "screen 2 is marked off, screen 1 is not")
        r = call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})
        streams = [d.get("stream", "") for d in r["displays"]]
        check(streams[1] == "blank" and streams[0].endswith("(Mosaic_Output_01)"), f"the PC is told to show black there and its stream on the other ({streams})")
        call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": [
            {"index": 1, "reachable": True, "playing": streams[0]}, {"index": 2, "reachable": True, "playing": "blank"}]})
        ep = next(x for x in call("GET", "/api/control")["endpoints"] if x["id"] == "wall-pc")
        check([s["blank"] for s in ep["screens"]] == [False, True] and ep["displaysBlank"] == 1 and not ep["blank"],
              f"the control summary lists each screen and which is off ({ep['screens']})")
        check(ep["displaysOk"] == 2, f"a screen showing black as asked counts as fine ({ep['displaysOk']} of 2)")
        saved = next(x for x in call("GET", "/api/layout")["endpoints"] if x["id"] == "wall-pc")
        check(saved["displays"][1].get("blank") is True, "it is saved with the layout (stays off through a restart)")
        e = call("POST", "/api/endpoints/wall-pc/blank", {"on": True})
        check(all(d.get("blank") for d in e["displays"]), "without a screen number, every screen of the PC goes off")
        ep = next(x for x in call("GET", "/api/control")["endpoints"] if x["id"] == "wall-pc")
        check(ep["blank"] and ep["displaysBlank"] == 2, "and the PC reads as off")
        e = call("POST", "/api/endpoints/wall-pc/blank", {"on": False, "display": 1})
        check([d.get("blank", False) for d in e["displays"]] == [False, True], "a screen number in the body works too: screen 1 back on")
        e = call("POST", "/api/endpoints/wall-pc/blank", {"on": False})
        r = call("POST", "/api/endpoints/checkin", {"host": "wall-pc", "screens": [], "panels": []})
        check(not any(d.get("blank") for d in e["displays"]) and all(d["stream"].startswith("") and d["stream"] != "blank" for d in r["displays"]),
              "all back on: both screens get their streams again")
        def refused(path, body):
            try:
                call("POST", path, body)
                return 0
            except urllib.error.HTTPError as ex:
                return ex.code
        check(refused("/api/endpoints/wall-pc/displays/9/blank", {"on": True}) == 400, "a screen the PC doesn't have is refused")
        check(refused("/api/endpoints/nobody/blank", {"on": True}) == 404, "and so is a PC that isn't set up")
        check(refused("/api/endpoints/spare-pc/blank", {"on": True}) == 400, "and one that doesn't run the Mosaic Receiver")

        print("one stream across a 2x2 of screens:", flush=True)
        call("POST", "/api/endpoints", {"name": "Quad PC", "host": "quad-pc", "player": "mosaic",
                                        "displays": [{"output": "out-1", "part": {"cols": 2, "rows": 2, "index": k}} for k in (1, 2, 3, 4)]})
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        crops = [d.get("crop") for d in r["displays"]]
        check(crops == [{"x": 0.0, "y": 0.0, "w": 0.5, "h": 0.5}, {"x": 0.5, "y": 0.0, "w": 0.5, "h": 0.5},
                        {"x": 0.0, "y": 0.5, "w": 0.5, "h": 0.5}, {"x": 0.5, "y": 0.5, "w": 0.5, "h": 0.5}],
              f"each screen gets its quarter of the one stream ({crops[1]})")
        check(len({d["stream"] for d in r["displays"]}) == 1 and r["displays"][0]["width"] == 960 and not any(d.get("error") for d in r["displays"]),
              "all four show the same stream, at a quarter of its size each")
        # Bezel correction: 40 px across and 20 px down are left out between the cells (out-1 is 1920 x 1080).
        gap = {"gapX": 40, "gapY": 20}
        call("PUT", "/api/endpoints/quad-pc", {"displays": [{"output": "out-1", "part": {"cols": 2, "rows": 2, "index": k, **gap}} for k in (1, 2, 3, 4)]})
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        c = [d["crop"] for d in r["displays"]]
        near = lambda a, b: abs(a - b) < 1e-9
        check(near(c[0]["w"], 940 / 1920) and near(c[0]["h"], 530 / 1080) and near(c[1]["x"], 980 / 1920) and near(c[2]["y"], 550 / 1080)
              and c[0]["x"] == 0 and c[1]["y"] == 0 and near(c[3]["x"] + c[3]["w"], 1) and near(c[3]["y"] + c[3]["h"], 1),
              f"bezel correction leaves the gap out between the cells and keeps the outer edges ({c[1]})")
        check(r["displays"][0]["width"] == 940 and r["displays"][0]["height"] == 530 and r["displays"][0]["part"]["gapX"] == 40, "and each cell is that much smaller")
        ep = next(e for e in json.loads(get("/api/endpoints")[1])["endpoints"] if e["id"] == "quad-pc")
        check(ep["displays"][3]["part"] == {"cols": 2, "rows": 2, "index": 4, "gapX": 40, "gapY": 20}, "the editor sees the gap")
        call("PUT", "/api/endpoints/quad-pc", {"displays": [{"output": "out-1", "part": {"cols": 2, "rows": 2, "index": k, "gapX": 5000}} for k in (1, 2, 3, 4)]})
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        check(r["displays"][0]["crop"]["w"] >= 0.25 - 1e-9, f"an oversized gap still leaves half the picture on the screens ({r['displays'][0]['crop']['w']:.3f})")
        # Identify: the PC's screens show their numbers for a while; not saved with the layout.
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        check(r["endpoint"]["identify"] is False, "identify is off unless asked for")
        ep = call("POST", "/api/endpoints/quad-pc/identify", {"on": True})
        check(540 < ep["identifySecondsLeft"] <= 600, f"identify turns on for 10 minutes ({ep['identifySecondsLeft']} s left)")
        r = call("POST", "/api/endpoints/checkin", {"host": "QUAD-PC.example.org", "screens": [], "panels": []})
        check(r["endpoint"]["identify"] is True and len(r["displays"]) == 4, "the check-in tells the PC to show its screen numbers, and still what it plays")
        saved = next(e for e in json.loads(get("/api/layout")[1])["endpoints"] if e["id"] == "quad-pc")
        check("identify" not in saved, "identify isn't saved with the layout")
        ep = call("POST", "/api/endpoints/quad-pc/identify", {"on": False})
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        check(ep["identifySecondsLeft"] == 0 and r["endpoint"]["identify"] is False, "and off again")
        try:
            call("POST", "/api/endpoints/spare-pc/identify", {"on": True})
            refused = False
        except urllib.error.HTTPError as ex:
            refused = ex.code == 400
        check(refused, "identify is refused for a PC that plays with Studio Monitor")
        # Stopped for remote support: the PC keeps its player closed for a while.
        def pause_code(path, body):
            try:
                call("POST", path, body)
                return 200
            except urllib.error.HTTPError as ex:
                return ex.code
        check(r["endpoint"]["pausedSeconds"] == 0, "a PC plays unless it's stopped for remote support")
        check(pause_code("/api/endpoints/quad-pc/pause", {"on": True}) == 409, "a PC whose dashboard is too old to stop its player is refused")
        checkin = lambda paused=False: call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": [], "canPause": True, "paused": paused})
        checkin()
        ep = call("POST", "/api/endpoints/quad-pc/pause", {"on": True})
        check(1790 < ep["pausedSecondsLeft"] <= 1800 and not ep["playerStopped"], f"it is stopped for 30 minutes ({ep['pausedSecondsLeft']} s left), not confirmed yet")
        check(1780 < checkin(True)["endpoint"]["pausedSeconds"] <= 1800, "the check-in tells the PC for how long")
        ep = next(e for e in json.loads(get("/api/endpoints")[1])["endpoints"] if e["id"] == "quad-pc")
        check(ep["playerStopped"] is True, "and the editor is told once its player is closed")
        control = {x["id"]: x["paused"] for x in call("GET", "/api/control")["endpoints"]}
        check(control["quad-pc"] is True and control["wall-pc"] is False, "the control summary says which PC is stopped")
        ep = call("POST", "/api/endpoints/quad-pc/pause", {"on": True, "minutes": 9999})
        check(ep["pausedSecondsLeft"] <= 4 * 3600, "never for more than 4 hours")
        ep = call("POST", "/api/endpoints/quad-pc/pause", {"on": False})
        check(ep["pausedSecondsLeft"] == 0 and checkin()["endpoint"]["pausedSeconds"] == 0, "and started again when asked")
        call("POST", "/api/endpoints/quad-pc/pause", {"on": True})
        ep = call("POST", "/api/endpoints/quad-pc/pause", {"on": False})
        check(0 < ep["pausedSecondsLeft"] <= 20 and checkin()["endpoint"]["pausedSeconds"] > 0, "started again before the PC heard of the stop: it is stopped first all the same")
        check(checkin(True)["endpoint"]["pausedSeconds"] == 0, "and starts again as soon as it says its player is closed")
        check(pause_code("/api/endpoints/nobody/pause", {"on": True}) == 404, "a PC that isn't set up can't be stopped")
        call("PUT", "/api/endpoints/quad-pc", {"player": "studio_monitor"})
        r = call("POST", "/api/endpoints/checkin", {"host": "quad-pc", "screens": [], "panels": []})
        check("Mosaic Receiver" in (r["displays"][0].get("error") or ""), "Studio Monitor can't show part of a stream, and says so")
        call("PUT", "/api/endpoints/quad-pc", {"displays": [{"output": "out-1"}]})
        ep = next(e for e in json.loads(get("/api/endpoints")[1])["endpoints"] if e["id"] == "quad-pc")
        check("part" not in ep["displays"][0] and "crop" not in ep["displays"][0], "back to the whole picture")
        call("DELETE", "/api/endpoints/quad-pc")

        print("colour correction:", flush=True)
        def mean_rgb(img):
            w, h, data = img
            n, acc = 0, [0, 0, 0]
            for i in range(0, len(data), 4 * 101):
                acc[0] += data[i + 2]; acc[1] += data[i + 1]; acc[2] += data[i]; n += 1
            return [a / n for a in acc]
        call("PATCH", "/api/outputs/out-1", {"color": None})
        pause(1.0)
        base_rgb = mean_rgb(frame("out-1"))
        call("PATCH", "/api/outputs/out-1", {"color": {"red": 0.5}})
        halved = lambda h: abs(h[0] - base_rgb[0] * 0.5) < 12 and abs(h[1] - base_rgb[1]) < 12
        wait_for(lambda: halved(mean_rgb(frame("out-1"))), timeout=15)
        half = mean_rgb(frame("out-1"))
        check(halved(half) and base_rgb[0] > 30, f"red gain 0.5 halves red only ({base_rgb[0]:.0f} -> {half[0]:.0f})")
        call("PATCH", "/api/outputs/out-1", {"color": {"red": 1, "saturation": 0}})
        pause(0.5)
        g = mean_rgb(frame("out-1"))
        check(max(g) - min(g) < 3, f"saturation 0 makes it grey ({[round(x) for x in g]})")
        call("PATCH", "/api/outputs/out-1", {"color": None})
        check("color" not in next(o for o in json.loads(get("/api/layout")[1])["outputs"] if o["id"] == "out-1"), "reset leaves no colour settings")

        print("capture card (built-in test device):", flush=True)
        devs = call("GET", "/api/capture")["devices"]
        check(any(d["kind"] == "test" for d in devs), f"capture devices listed ({[d['name'] for d in devs]})")
        call("POST", "/api/sources", {"id": "cap", "name": "Capture", "type": "capture", "device": "Mosaic test capture", "rect": {"x": 0, "y": 0, "w": 64, "h": 36}})
        call("POST", "/api/outputs", {"id": "cap-ndi", "name": "Capture (NDI)", "source": "cap", "crop": {"x": 0, "y": 0, "w": 1280, "h": 720}, "width": 1280, "height": 720, "pixelFormat": "bgra"})
        pause(1.5)
        want = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]
        def bars_of(img):
            # Two points in each bar: the device's moving white bar (24 px) can cover one, not both.
            return [[pixel(img, x - 50, 360), pixel(img, x + 50, 360)] for x in range(80, 1280, 160)]
        def bars_match(got, tol):
            return all(any(close(g, w_, tol) for g in pair) for pair, w_ in zip(got, want))
        bars = bars_of(frame("cap-ndi"))
        check(bars_match(bars, 30), f"a capture source sent as NDI carries its picture ({[b[0] for b in bars[:3]]}...)")
        st = next(c for c in call("GET", "/api/capture")["open"] if c["name"] == "Mosaic test capture")
        check(st["width"] == 1280 and st["fps"] > 20, f"the device runs ({st['width']}x{st['height']}, {st['fps']:.0f} fps)")
        call("DELETE", "/api/outputs/cap-ndi")
        call("DELETE", "/api/sources/cap")
        # The same bars arriving as UYVY (how NDI sources come in), unpacked to RGB on the GPU.
        call("POST", "/api/sources", {"id": "capu", "name": "Capture UYVY", "type": "capture", "device": "Mosaic test capture (UYVY)", "rect": {"x": 0, "y": 0, "w": 64, "h": 36}})
        call("POST", "/api/outputs", {"id": "capu-ndi", "name": "Capture UYVY (NDI)", "source": "capu", "crop": {"x": 0, "y": 0, "w": 1280, "h": 720}, "width": 1280, "height": 720, "pixelFormat": "bgra"})
        pause(1.5)
        got = bars_of(frame("capu-ndi"))
        check(bars_match(got, 6), f"a UYVY source is unpacked to the right colours ({got})")
        # An input nothing shows is not copied to the GPU, but its signal stays known and its
        # picture is back as soon as something shows it again.
        call("DELETE", "/api/outputs/capu-ndi")
        call("PATCH", "/api/sources/capu", {"enabled": False})
        pause(4)
        hid = next(x for x in json.loads(get("/api/metrics")[1])["sources"] if x["id"] == "capu")
        check(hid.get("signal") == "ok" and hid.get("width") == 1280, f"an input that isn't on screen still reports its signal and size ({hid.get('signal')}, {hid.get('width')}x{hid.get('height')})")
        call("PATCH", "/api/sources/capu", {"enabled": True})
        call("POST", "/api/outputs", {"id": "capu-ndi", "name": "Capture UYVY (NDI)", "source": "capu", "crop": {"x": 0, "y": 0, "w": 1280, "h": 720}, "width": 1280, "height": 720, "pixelFormat": "bgra"})
        pause(1.5)
        got = bars_of(frame("capu-ndi"))
        check(bars_match(got, 6), "and its picture is back when it is shown again")
        call("DELETE", "/api/outputs/capu-ndi")
        call("DELETE", "/api/sources/capu")

        print("display outputs:", flush=True)
        call("PATCH", "/api/outputs/out-5", {"display": "\\\\.\\DISPLAY99"})
        pause(1)
        m5 = next(o for o in json.loads(get("/api/metrics")[1])["outputs"] if o["id"] == "out-5")
        check(m5["sink"] == "display" and m5.get("error"), f"an output on a monitor that isn't there says why ({m5.get('error')})")
        call("PATCH", "/api/outputs/out-5", {"delayMs": 250, "displayMode": {"width": 1920, "height": 1080, "refreshHz": 60}})
        o5 = next(o for o in json.loads(get("/api/layout")[1])["outputs"] if o["id"] == "out-5")
        check(o5.get("delayMs") == 250 and o5.get("displayMode") == {"width": 1920, "height": 1080, "refreshHz": 60},
              f"a display output keeps its delay and monitor mode ({o5.get('delayMs')}, {o5.get('displayMode')})")
        pause(0.5)
        call("PATCH", "/api/outputs/out-5", {"delayMs": 5000, "displayMode": None})
        o5 = next(o for o in json.loads(get("/api/layout")[1])["outputs"] if o["id"] == "out-5")
        check(o5.get("delayMs") == 1000 and "displayMode" not in o5, f"delay capped at 1 s, mode reset by null ({o5.get('delayMs')}, {o5.get('displayMode')})")
        call("PATCH", "/api/outputs/out-5", {"delayMs": 0})
        pause(1)
        call("PATCH", "/api/outputs/out-5", {"display": ""})
        pause(1)
        m5 = next(o for o in json.loads(get("/api/metrics")[1])["outputs"] if o["id"] == "out-5")
        check(m5["sink"] != "display", "back to an NDI stream")
        gpus = call("GET", "/api/gpus")["gpus"]
        print(f"  (GPUs: {[g['name'] for g in gpus]})")

        print("canvases:", flush=True)
        r = call("POST", "/api/canvases", {"name": "Wall Two"})
        c2 = r["id"]
        call("POST", "/api/walls", {"id": "w2", "name": "Wall two", "cols": 2, "rows": 1, "outputWidth": 640, "outputHeight": 360}, canvas=c2)
        l2 = json.loads(get("/api/layout", canvas=c2)[1])
        names2 = [o["ndiName"] for o in l2["outputs"]]
        check(names2 == ["Wall_Two_01", "Wall_Two_02"], f"a new canvas names its streams after itself ({names2})")
        check(len(json.loads(get("/api/layout")[1])["outputs"]) == 5, "the first canvas is untouched")
        pause(1.5)
        check(wait_for(lambda: frame_id(c2) > 5, timeout=30), "the second canvas renders at the same time")
        # A PC that knows its monitors makes an output wait for one that isn't there, before any
        # question of who uses it: so there this takes a monitor that exists (the first listed).
        listed = [l.split()[0] for l in subprocess.run([args.engine, "--monitors"], capture_output=True, text=True, timeout=60).stdout.splitlines()
                  if l.strip().startswith("\\\\.\\")]
        shared = listed[0] if listed else "\\\\.\\DISPLAY98"
        call("PATCH", "/api/outputs/out-5", {"display": shared})
        pause(0.5)
        call("PATCH", "/api/outputs/w2-1", {"display": shared}, canvas=c2)
        pause(1)
        e2 = next(o for o in json.loads(get("/api/metrics", canvas=c2)[1])["outputs"] if o["id"] == "w2-1").get("error", "")
        check("already used by" in e2, f"a monitor another canvas shows is refused ({e2})")
        call("PATCH", "/api/outputs/w2-1", {"display": ""}, canvas=c2)
        call("PATCH", "/api/outputs/out-5", {"display": ""})
        pause(1)
        call("POST", "/api/endpoints", {"name": "Two A", "host": "two-a", "player": "mosaic", "displays": [{"output": "w2-1"}]}, canvas=c2)
        call("POST", "/api/endpoints", {"name": "Two B", "host": "two-b", "player": "mosaic", "displays": [{"output": "w2-2"}]}, canvas=c2)
        r = call("POST", "/api/endpoints/checkin", {"host": "two-a", "screens": [], "panels": []})
        check(r["layout"] == l2["id"] and r["displays"][0]["stream"].endswith("(Wall_Two_01)"), "a PC set up on the second canvas gets its streams")
        shown = lambda off: [[1000 + i, 5_000_000 + i * 33333 + off] for i in range(40)]
        call("POST", "/api/endpoints/checkin", {"host": "two-a", "screens": [], "panels": [], "receiver": {"shownAtEngine": shown(0)}})
        call("POST", "/api/endpoints/checkin", {"host": "two-b", "screens": [], "panels": [], "receiver": {"shownAtEngine": shown(6000)}})
        gs = json.loads(get("/api/endpoints", canvas=c2)[1])["groupSync"]
        check(gs.get("pcs") == 2 and abs(gs.get("spreadMs", 0) - 6) < 0.5, f"the canvas's PCs are compared ({gs})")
        check(any(x["host"] == "two-a" for x in json.loads(get("/api/endpoints")[1]).get("elsewhere", [])), "the first canvas lists them as on another canvas")
        call("POST", f"/api/canvases/{c2}/simulate-gpu-loss", {})
        f1 = frame_id()
        def restarted():
            try:
                c = next(x for x in call("GET", "/api/canvases")["canvases"] if x["id"] == c2)
                return c["restarts"] >= 1 and c["running"] and not c["error"] and frame_id(c2) > 3
            except Exception:  # between stopping and starting again it doesn't answer
                return False
        check(wait_for(restarted, timeout=60, every=0.5), "a canvas whose GPU device is lost starts again by itself")
        check(wait_for(lambda: frame_id() > f1 + 5, timeout=20), "the other canvas kept running")
        call("DELETE", f"/api/canvases/{c2}")
        try:
            call("PATCH", "/api/outputs/w2-1", {"name": "x"}, canvas=c2)
            refused = False
        except urllib.error.HTTPError as ex:
            refused = ex.code == 409
        check(refused, "a change aimed at a stopped canvas is refused")
        check(len(call("GET", "/api/canvases")["canvases"]) == 1, "the canvas is stopped")

        print("frame delivery:", flush=True)
        pause(2)
        m = json.loads(get("/api/metrics")[1])
        json.dump(m, open(os.path.join(args.out, "metrics.json"), "w"), indent=2)
        s = m["sync"]
        check(m["engine"]["frameId"] > 30, f"rendered {m['engine']['frameId']} frames")
        check(all(o["framesSent"] > 0 for o in m["outputs"]), "every output sent frames")
        check(s["framesPartial"] == 0, f"no partial frames ({s['framesComplete']} complete, {s['framesPartial']} partial)")

        for i in range(1, 6):
            try:
                open(os.path.join(args.out, f"out-{i}.jpg"), "wb").write(get(f"/api/outputs/out-{i}/snapshot.jpg")[1])
            except Exception as ex:
                print(f"  (snapshot out-{i} failed: {ex})")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
        log.close()

print("display outputs follow their monitor:", flush=True)
mm = subprocess.run([args.engine, "--monitors"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in mm.stdout.splitlines()), end="", flush=True)
check(mm.returncode == 0 and "MONITOR MATCH PASSED" in mm.stdout, "an output stays with its monitor, waits while it is off, and this PC's monitors can be listed")

print("a canvas picks the GPU its monitors are on:", flush=True)
gg = subprocess.run([args.engine, "--gpu-self-test"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in gg.stdout.splitlines()), end="", flush=True)
check(gg.returncode == 0 and "all passed" in gg.stdout, "with two cards of the same model numbered either way round, a canvas ends up on the one its monitor is on")

print("the network adapters can be read:", flush=True)
nn = subprocess.run([args.engine, "--net-self-test"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in nn.stdout.splitlines()), end="", flush=True)
check(nn.returncode == 0 and "all passed" in nn.stdout, "bytes in and out, multicast and broadcast apart, discards; and this machine's own adapters")

print("a stream's frames are shown one after another:", flush=True)
pp = subprocess.run([args.engine, "--pacer-self-test"], capture_output=True, text=True, timeout=120)
print("".join("  " + line + "\n" for line in pp.stdout.splitlines()), end="", flush=True)
check(pp.returncode == 0 and "all passed" in pp.stdout, "frames arriving unevenly are shown evenly, at the canvas's rate, a multiple and a fraction of it; a stream that stops, a canvas that stands still")

print("an input is connected again by name when it may be on another stream:", flush=True)
ww = subprocess.run([args.engine, "--source-watch-self-test"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in ww.stdout.splitlines()), end="", flush=True)
check(ww.returncode == 0 and "all passed" in ww.stdout, "when its signal drops, when discovery lists it at another address, when it goes silent; and a source that is fine is left alone")

print("graphics cards slowed down by heat are noticed:", flush=True)
tt = subprocess.run([args.engine, "--heat-self-test"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in tt.stdout.splitlines()), end="", flush=True)
check(tt.returncode == 0 and "all passed" in tt.stdout, "why a card was slowed down and for how much of the last ten minutes; and this machine's cards are read, or it says why not")

print("the history records what happened:", flush=True)
hh = subprocess.run([args.engine, "--history-self-test"], capture_output=True, text=True, timeout=60)
print("".join("  " + line + "\n" for line in hh.stdout.splitlines()), end="", flush=True)
check(hh.returncode == 0 and "all passed" in hh.stdout, "freezes, lost signals, resolution changes, slow canvases and dropped frames become events, kept on disk")

# NDI streams that can't start at first: like a canvas starting again while its old streams still
# hold their names. A test NDI system refuses each name 6 times (the engine's first 5 quick tries
# and one retry), so the streams can only come up through the engine trying again later.
print("NDI streams that can't start at first:", flush=True)
with tempfile.TemporaryDirectory() as tmp:
    os.makedirs(f"{tmp}/layouts")
    json.dump(layout, open(f"{tmp}/layouts/ci.json", "w"))
    log = open(os.path.join(args.out, "engine-retry.log"), "w")
    proc = subprocess.Popen([args.engine, "--data", f"{tmp}/data", "--layouts", f"{tmp}/layouts", "--layout", "ci", "--port", str(args.port)],
                            stderr=log, stdout=log, env=dict(os.environ, MOSAIC_TEST_NDI_SENDER_FAILS="6", MOSAIC_STALL_SECONDS="4", MOSAIC_ROLLOUT_PROOF_S="1", MOSAIC_TEST_NDI_UNEVEN_FPS=str(layout["frameRate"])))
    try:
        for _ in range(60):
            try:
                get("/api/health", timeout=2)
                break
            except Exception:
                time.sleep(0.5)
        sinks = lambda: {o["id"]: (o["sink"], o.get("error", "")) for o in json.loads(get("/api/metrics")[1])["outputs"]}
        first = wait_for(sinks, timeout=30)
        check(first and all(k == "null" and "trying again" in e for k, e in first.values()),
              f"a stream that can't start says so ({first and next(iter(first.values()))})")
        up = wait_for(lambda: all(k == "ndi" and not e for k, e in sinks().values()), timeout=20, every=0.5)
        check(up, f"and starts by itself a few seconds later ({sinks()})")
        sent = lambda: {o["id"]: o["framesSent"] for o in json.loads(get("/api/metrics")[1])["outputs"]}
        a = sent()
        time.sleep(1.5)
        b = sent()
        check(all(b[i] > a[i] for i in a), "and sends frames on it")

        # A canvas that stops drawing while the engine goes on answering: the watchdog must hear of it.
        # (A monitor switched off at the venue left every canvas standing still for eight hours.)
        print("a canvas that stops drawing:", flush=True)
        def health():
            try:
                return 200, json.loads(get("/api/health", timeout=2)[1])
            except urllib.error.HTTPError as ex:
                return ex.code, json.loads(ex.read() or b"{}")
            except Exception as ex:
                return 0, {"error": str(ex)}
        check(health() == (200, {"ok": True}), "a drawing engine says it is well")
        main_canvas = call("GET", "/api/canvases")["canvases"][0]["id"]
        call("POST", f"/api/canvases/{main_canvas}/simulate-hang?seconds=16", {})
        unwell = wait_for(lambda: health()[0] == 503 and health(), timeout=14, every=0.5)
        check(unwell and unwell[1].get("ok") is False and "has drawn nothing for" in unwell[1].get("stalled", "") and "held by a test" in unwell[1].get("stalled", ""),
              f"standing still for a few seconds, it says it is not, with which canvas and what it was doing ({unwell})")
        events = json.loads(get("/api/system/history?kind=events&tail=50")[1])["lines"]
        check(any("has drawn nothing for" in str(e) for e in events), "and the history records it")
        check(wait_for(lambda: health()[0] == 200, timeout=25, every=0.5), "drawing again, it says it is well again")

        # Tiles showing the same stream: the stream is copied to the GPU once, not once a tile.
        # (Four tiles of two 4K Apple TV streams took a 60 fps canvas to 25 fps at the venue.)
        print("several tiles showing one stream:", flush=True)
        tiles = {}
        for name, letter, x, y in (("a1", "A", 0, 0), ("a2", "A", 960, 0), ("b1", "B", 0, 540), ("b2", "B", 960, 540)):
            tiles[name] = call("POST", "/api/sources", {"name": name, "type": "ndi", "ndiName": f"TEST ({letter})", "rect": {"x": x, "y": y, "w": 960, "h": 540}})["id"]
        at = {"a1": (480, 270), "a2": (1440, 270), "b1": (480, 810), "b2": (1440, 810)}
        status = lambda: {x["id"]: x["status"] for x in json.loads(get("/api/sources")[1])["sources"]}
        shown = lambda: {n: pixel(frame("out-1"), *at[n]) for n in at}
        grey = lambda p: max(p) - min(p) <= 12 and 20 < p[0] < 200
        pause(1.0, 20)
        px, st = shown(), status()
        check(all(grey(px[n]) for n in px) and close(px["a1"], px["a2"], 6) and close(px["b1"], px["b2"], 6) and px["b1"][0] - px["a1"][0] > 20,
              f"each tile shows its stream, and tiles of one stream match ({px})")
        shared = {n: st[tiles[n]].get("sharedWith") for n in tiles}
        check(sorted(v is not None for v in (shared["a1"], shared["a2"])) == [False, True] and sorted(v is not None for v in (shared["b1"], shared["b2"])) == [False, True],
              f"one tile of each stream copies it and the other draws the same picture ({shared})")
        copied = lambda: (json.loads(get("/api/metrics")[1])["engine"]["inputCopiedMB"], frame_id())
        m0, f0 = copied()
        pause(1.0, 20)
        m1, f1 = copied()
        per = (m1 - m0) / max(1, f1 - f0)
        check(per <= 2 * 4.15 * 1.1, f"two streams' worth is copied each frame, not four, and at half size for tiles this small ({per:.1f} MB a frame; a 4K frame is 16.6 MB, halved 4.1)")
        check(all(st[tiles[n]].get("copiedAt") == "1920x1080" for n in tiles), f"a 4K stream shown 960 wide is copied at 1920x1080 ({[st[tiles[n]].get('copiedAt') for n in tiles]})")
        # The tile that was copying goes away: the other carries on with the picture by itself.
        first = next(n for n in ("a1", "a2") if shared[n] is None)
        other = "a2" if first == "a1" else "a1"
        call("DELETE", f"/api/sources/{tiles[first]}")
        pause(0.5, 12)
        px, st = shown(), status()
        check(grey(px[other]) and close(px[other], px["b1"], 255) and px["b1"][0] - px[other][0] > 20 and "sharedWith" not in st[tiles[other]],
              f"when the copying tile is removed, the other keeps showing the stream on its own ({px[other]}, {st[tiles[other]]})")
        call("PATCH", f"/api/sources/{tiles['b1']}", {"enabled": False})
        pause(0.5, 12)
        px, st = shown(), status()
        check(grey(px["b2"]) and "sharedWith" not in st[tiles["b2"]], f"and when one is switched off, the other still shows it ({px['b2']}, {st[tiles['b2']]})")
        call("PATCH", f"/api/sources/{tiles['b1']}", {"enabled": True})
        pause(0.5, 12)
        px = shown()
        check(grey(px["b1"]) and close(px["b1"], px["b2"], 6), f"switched on again, both show it ({px['b1']}, {px['b2']})")
        for n in tiles:
            if n != first:
                call("DELETE", f"/api/sources/{tiles[n]}")

        # A stream copied at half size looks the same as one copied whole: the same four-colour
        # picture as a small tile (halved) over itself filling the canvas (as it comes).
        print("a stream shown small is copied at half size:", flush=True)
        whole = call("POST", "/api/sources", {"name": "whole", "type": "ndi", "ndiName": "TEST (R)", "rect": {"x": 0, "y": 0, "w": 3840, "h": 2160}})["id"]
        small = call("POST", "/api/sources", {"name": "small", "type": "ndi", "ndiName": "TEST (Q)", "rect": {"x": 0, "y": 0, "w": 960, "h": 540}})["id"]
        pause(1.0, 20)
        st = status()
        check(st[small].get("copiedAt") == "1920x1080" and "copiedAt" not in st[whole], f"the small one is halved, the one filling the canvas is not ({st[small].get('copiedAt')}, {st[whole].get('copiedAt')})")
        o1 = frame("out-1")
        big = {"tl": pixel(o1, 1440, 810), "tr": pixel(frame("out-2"), 960, 540), "bl": pixel(frame("out-3"), 960, 540), "br": pixel(frame("out-4"), 960, 540)}
        tile = {"tl": pixel(o1, 240, 135), "tr": pixel(o1, 720, 135), "bl": pixel(o1, 240, 405), "br": pixel(o1, 720, 405)}
        check(all(close(big[k], tile[k], 6) for k in big) and not close(big["tl"], big["tr"], 30) and not close(big["bl"], big["br"], 30),
              f"its four quarters are the same colours either way (whole {big}, halved {tile})")
        edge = [pixel(o1, 478, 135), pixel(o1, 482, 135), pixel(o1, 240, 268), pixel(o1, 240, 272)]
        check(close(edge[0], tile["tl"], 6) and close(edge[1], tile["tr"], 6) and close(edge[2], tile["tl"], 6) and close(edge[3], tile["bl"], 6),
              f"and they meet in the middle of the tile, not a pixel off ({edge})")
        # Made larger than half the stream's size, it is copied whole again.
        call("PATCH", f"/api/sources/{small}", {"rect": {"x": 0, "y": 0, "w": 1924, "h": 1082}})
        pause(0.5, 12)
        st = status()
        check("copiedAt" not in st[small] and close(pixel(frame("out-1"), 480, 270), tile["tl"], 6), f"made larger than half its size, it is copied whole again ({st[small].get('copiedAt')})")
        # How evenly a stream's frames are drawn: every canvas frame either draws a new frame of it
        # or shows the last one again, and the frames it never drew are counted as passed over.
        def paced():
            m = call("GET", "/api/metrics")
            src = next(x for x in m["sources"] if x["id"] == whole)
            return m["engine"]["frameId"], src["framesDrawn"], src["framesRepeated"], src["framesSkipped"], src["framesReceived"]
        p0 = paced()
        pause(2.0, 30)
        p1 = paced()
        frames, drawn, again, skipped, arrived = (b - a for a, b in zip(p0, p1))
        check(drawn > 0 and abs(drawn + again - frames) <= 3, f"each canvas frame drew a new frame of a stream or showed the last again ({frames} canvas frames: {drawn} new, {again} again)")
        check(abs(drawn + skipped - arrived) <= 3, f"and the frames it never drew are counted as passed over ({arrived} arrived: {drawn} drawn, {skipped} passed over)")
        call("DELETE", f"/api/sources/{small}")
        call("DELETE", f"/api/sources/{whole}")

        # A stream whose frames arrive unevenly ("TEST (X)": each up to two frames' time late, at
        # the canvas's own rate). Shown one after another, next to none is shown twice or passed
        # over; taking the newest each time, as before, about one canvas frame in four is a repeat.
        print("a stream whose frames arrive unevenly is shown evenly:", flush=True)
        uneven = call("POST", "/api/sources", {"name": "uneven", "type": "ndi", "ndiName": "TEST (X)", "rect": {"x": 0, "y": 0, "w": 3840, "h": 2160}})["id"]
        def evenness():
            m = call("GET", "/api/metrics")
            src = next(x for x in m["sources"] if x["id"] == uneven)
            return (m["engine"]["frameId"], src["framesRepeated"], src["framesSkipped"], m["engine"]["lateFrames"]), src.get("paced")
        def measure():
            # A picture is asked for before each wait: a canvas nobody watches goes idle after 15 s,
            # and an idle canvas neither paces nor counts (a slow machine takes that long here).
            frame("out-1")
            pause(2.0, 24)  # settled: it has been caught short once or twice and dropped back
            frame("out-1")
            a, _ = evenness()
            pause(3.0, 40)
            b, how = evenness()
            frames, again, skipped, late = (y - x for x, y in zip(a, b))
            return frames, again, skipped, late, how
        def measured(good):
            # Up to three goes: one pause of the machine in the middle (another program, a laptop
            # dozing) passes a dozen frames over at once, and says nothing about how frames are taken.
            for _ in range(3):
                m = measure()
                if good(*m):
                    break
            return m
        even = lambda frames, again, skipped, late, how: how is not None and again + skipped <= max(4, frames // 20) + 3 * late
        frames, again, skipped, late, how = measured(even)
        call("PUT", "/api/system/ndi", {"evenFrames": False})
        frames0, again0, skipped0, late0, how0 = measured(lambda frames, again, skipped, late, how: again >= frames // 8 and skipped >= frames // 8)
        call("PUT", "/api/system/ndi", {"evenFrames": True})
        frames1, again1, skipped1, late1, how1 = measured(even)
        # Only where the canvas keeps its rate: one that is late for most of its frames (GitHub's
        # runner draws this 4K canvas in software, several times too slowly) can't show every frame
        # of a stream at that rate however it takes them. The logic itself is checked on every
        # machine by --pacer-self-test above.
        if max(late, late0, late1) > min(frames, frames0, frames1) // 4:
            check(how is not None and how.get("step") == 1 and how0 is None and how1 is not None,
                  f"this machine draws the canvas too slowly to compare (late {late}, {late0} and {late1} times in {frames} frames); pacing goes on, off and on again ({how})")
        else:
            check(how0 is None and again0 >= frames0 // 8 and skipped0 >= frames0 // 8,
                  f"taking the newest frame each time, many are shown twice and as many passed over ({frames0} canvas frames: {again0} again, {skipped0} passed over)")
            check(how is not None and how.get("step") == 1 and again + skipped <= max(4, frames // 20) + 3 * late,
                  f"shown one after another, next to none ({frames} canvas frames: {again} again, {skipped} passed over, the canvas late {late} times; {how})")
            check(how1 is not None and again1 + skipped1 <= max(4, frames1 // 20) + 3 * late1,
                  f"and again after it was switched off and back on ({frames1} canvas frames: {again1} again, {skipped1} passed over, the canvas late {late1} times)")
            check(how is not None and how.get("behind", 9) <= 4, f"within a few frames of the newest ({how})")
        call("DELETE", f"/api/sources/{uneven}")

        # Nobody watching: no receiver on any stream (this test NDI system has none), no screen,
        # nobody asking for a picture. The canvas drops to a few frames a second, and is back
        # at full rate as soon as a picture is asked for.
        print("a canvas nobody is watching idles:", flush=True)
        eng = lambda: json.loads(get("/api/metrics")[1])["engine"]
        went = wait_for(lambda: eng().get("idle"), timeout=40, every=1.0)
        check(went, "with no receiver connected and no picture asked for, it goes idle")
        a, t0 = eng()["frameId"], time.time()
        time.sleep(4)
        b, dt = eng()["frameId"], time.time() - t0
        check(0 < (b - a) / dt <= 6, f"idle, it renders a few frames a second, not {layout['frameRate']:.0f} ({(b - a) / dt:.1f} a second)")
        s0 = sent()
        time.sleep(1.5)
        check(all(sent()[i] > s0[i] for i in s0), "and its streams keep sending, so a receiver can connect")
        frame("out-1")
        check(not eng().get("idle"), "a picture asked for wakes it")
        a, t0 = eng()["frameId"], time.time()
        time.sleep(2)
        rate = (eng()["frameId"] - a) / (time.time() - t0)
        check(rate > min(layout["frameRate"], 8) * 0.7, f"and it renders at its full rate again ({rate:.1f} a second)")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
        log.close()
    print("  " + "\n  ".join(l.strip() for l in open(os.path.join(args.out, "engine-retry.log")) if "NDI sender" in l)[:600], flush=True)

print(f"\n{'FAILED: ' + str(len(failures)) + ' check(s)' if failures else 'ALL CHECKS PASSED'}")
sys.exit(1 if failures else 0)
