"""Checks "Stop for remote support" on a receiving PC (videowall.py): the player closes and stays
closed while the dashboard keeps checking in, also through a restart of the dashboard, and it
comes back when told to or when the time is up. Runs the real dashboard code against a stand-in
engine, with the real receiver when given one, else a stand-in.
  python tools/check_pause.py [path to mosaic_receiver]"""
import importlib.util
import json
import os
import shutil
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent.parent))  # what videowall.py imports from beside itself
receiver = str(Path(sys.argv[1]).resolve()) if len(sys.argv) > 1 else None
work = Path(tempfile.mkdtemp())
failures = []

STAND_IN = """#!%s
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer
class H(BaseHTTPRequestHandler):
    def reply(self):
        self.rfile.read(int(self.headers.get("Content-Length") or 0))
        self.send_response(200); self.end_headers(); self.wfile.write(b'{"ok": true, "displays": []}')
    do_GET = do_PUT = reply
    def log_message(self, *a): pass
HTTPServer(("127.0.0.1", int(sys.argv[2])), H).serve_forever()
""" % sys.executable


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what, flush=True)
    if not ok:
        failures.append(what)


def wait_for(fn, timeout=15):
    end = time.time() + timeout
    while time.time() < end:
        if fn():
            return True
        time.sleep(0.1)
    return False


# The engine's side of a check-in.
engine = {"paused_until": 0.0, "checkins": [], "up": True}


class Engine(BaseHTTPRequestHandler):
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if not engine["up"]:
            self.send_error(503)
            return
        engine["checkins"].append(body)
        reply = json.dumps({"endpoint": {"id": "pc", "name": "Wall PC", "player": "mosaic", "pausedSeconds": max(0, engine["paused_until"] - time.time())},
                            "displays": [{"index": 1, "stream": "synthetic", "label": "One"}], "receiverPackage": None, "update": None}).encode()
        self.send_response(200)
        self.end_headers()
        self.wfile.write(reply)

    def log_message(self, *a):
        pass


server = ThreadingHTTPServer(("127.0.0.1", 0), Engine)
threading.Thread(target=server.serve_forever, daemon=True).start()


def dashboard():
    """The dashboard's code, freshly started (it reads its saved config again)."""
    spec = importlib.util.spec_from_file_location("videowall", here.parent.parent / "videowall.py")
    vw = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vw)
    vw.CONFIG_PATH = work / "config.json"
    vw.LOG_DIR = work / "logs"
    vw.RECEIVER_PORT = 18095
    vw.find_receiver_exe = lambda: exe
    vw.mosaic_watchdog = lambda: None  # the engine is the stand-in above: never start or stop a real one
    vw.load_config()
    vw.config["mosaic"] = {"enabled": True, "host": "127.0.0.1", "port": server.server_address[1]}
    vw.config["manage_processes"] = False
    vw.state["phase"] = "running"
    return vw


if receiver:
    exe = receiver
else:
    exe = str(work / "mosaic_receiver")
    Path(exe).write_text(STAND_IN)
    os.chmod(exe, 0o755)

vw = dashboard()
up = lambda: vw.receiver_call("GET", "/health") is not None
try:
    vw.endpoint_checkin()
    check(wait_for(up), "the player runs")
    check(engine["checkins"][-1].get("canPause") is not None, "the PC says whether it can be stopped from the editor")
    vw.endpoint_checkin()
    check(engine["checkins"][-1]["canPause"] is True and engine["checkins"][-1]["paused"] is False, "it can, and it isn't stopped")

    engine["paused_until"] = time.time() + 600  # far longer than these checks take, also on a slow machine
    vw.endpoint_checkin()
    check(not up(), "told to stop, it closes the player at that check-in")
    check(vw.endpoint_state.get("hurry") is True, "and checks in again right away")
    vw.endpoint_checkin()
    check(engine["checkins"][-1]["paused"] is True, "that check-in tells the engine the player is closed")
    for _ in range(3):
        vw.watchdog_tick()
        vw.endpoint_checkin()
    check(not up(), "the watchdog and later check-ins leave it closed")
    check("remote support" in vw.status_payload()["phase"], "the PC's own dashboard says why")

    # A player that got started anyway (one starting up at that very moment).
    until, vw.config["paused_until"] = vw.config["paused_until"], 0
    vw.receiver_state["last_start"] = 0
    vw.start_receiver()
    started = up()
    vw.config["paused_until"] = until
    vw.save_config()
    vw.watchdog_tick()
    check(started and not up(), "one that was just starting is closed again by the watchdog")

    engine["up"] = False
    vw = dashboard()
    check(300 < vw.paused_seconds() <= 600, "after a restart of the dashboard it still knows it's stopped")
    vw.sync_receiver()
    vw.watchdog_tick()
    vw.endpoint_checkin()
    check(not up(), "and stays closed, also with the engine away")
    engine["up"] = True

    engine["paused_until"] = 0
    vw.endpoint_checkin()
    check(wait_for(up), "told to start again, the player is back at that check-in")
    check(vw.status_payload()["phase"] == "running", "and the dashboard reads as running")

    engine["paused_until"] = time.time() + 12
    vw.endpoint_checkin()
    stopped = not up()
    engine["up"] = False
    time.sleep(5)
    vw.watchdog_tick()
    held = not up()
    time.sleep(8)
    vw.watchdog_tick()
    check(stopped and held and wait_for(up), "with the engine away it starts again by itself when the time is up")

    # The dashboard's own restart button: this player again, never Studio Monitors over it.
    opened = []
    vw.launch_instances = lambda n: opened.append(n)
    vw.processes_managed, vw.kill_all_instances = (lambda: True), (lambda: opened.append("closed"))
    before = vw.receiver_state["proc"].pid
    vw.restart_player("test")
    check(wait_for(up) and vw.receiver_state["proc"].pid != before, "the restart button starts the player again")
    check(opened == ["closed"], "closes Studio Monitors left over it and opens none")

    # A screen getting another output's stream (the receiver says which).
    real, saved = vw.receiver_call, vw.config.get("receiver_displays")
    vw.config["receiver_displays"] = [{"index": 1, "stream": "MEDIA (Out_07)", "label": "One"}]
    vw.receiver_call = lambda *a, **k: {"displays": [{"index": 1, "status": "wrong stream", "wrongStream": "Out_11"}]}
    panel = vw.receiver_panels()[0][0]
    check(panel["playing"] == "MEDIA (Out_11)" and panel["reachable"], "a wrong stream is reported by its name, not as playing the right one")
    restarts, now = [], {"d": {"index": 1, "label": "One", "wrongStream": "Out_11", "gaveUp": False}}
    vw.receiver_call = lambda *a, **k: {"displays": [now["d"]]}
    restart, vw.restart_player = vw.restart_player, restarts.append
    vw.watch_streams()
    check(not restarts, "while the player is still trying by itself it's left alone")
    now["d"]["gaveUp"] = True
    for _ in range(3):
        vw.watch_streams()
    check(len(restarts) == 1, "when that didn't help the player is started again, once")
    now["d"] = {"index": 1, "label": "One", "wrongStream": "", "gaveUp": False}
    vw.watch_streams()
    vw.receiver_state["right_since"] -= 130
    vw.watch_streams()
    now["d"] = {"index": 1, "label": "One", "wrongStream": "Out_11", "gaveUp": True}
    vw.watch_streams()
    check(len(restarts) == 2, "and again only after every screen was right for a while")
    vw.restart_player = restart
    vw.receiver_call, vw.config["receiver_displays"] = real, saved

    vw.config["paused_until"] = time.time() + 30 * 86400
    check(vw.paused_seconds() == 0, "an end time weeks away (the PC's clock jumped) doesn't keep it stopped")
finally:
    vw.stop_receiver()
    shutil.rmtree(work, ignore_errors=True)
print("\n%s" % ("%d check(s) FAILED" % len(failures) if failures else "all checks passed"))
sys.exit(1 if failures else 0)
