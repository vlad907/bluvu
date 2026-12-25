"""Checks how a receiving PC takes a new Mosaic Receiver (videowall.py): one that Windows won't
start never replaces the running one, one that starts but doesn't come up is taken back, and a
good one goes in. Runs the real dashboard code with stand-in programs (not on Windows: they are
scripts).
  python tools/check_update.py"""
import importlib.util
import os
import shutil
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent.parent))
work = Path(tempfile.mkdtemp())
failures = []

GOOD = """#!%s
# %%s
import sys
if "--help" in sys.argv: sys.exit(0)
from http.server import BaseHTTPRequestHandler, HTTPServer
class H(BaseHTTPRequestHandler):
    def reply(self):
        self.rfile.read(int(self.headers.get("Content-Length") or 0))
        self.send_response(200); self.end_headers(); self.wfile.write(b'{"ok": true, "displays": []}')
    do_GET = do_PUT = reply
    def log_message(self, *a): pass
HTTPServer(("127.0.0.1", int(sys.argv[2])), H).serve_forever()
""" % sys.executable
BLOCKED = "#!/nonexistent/blocked\n"  # the system refuses to run it
SILENT = "#!%s\nimport sys, time\nif '--help' not in sys.argv: time.sleep(600)\n" % sys.executable  # runs, never answers


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what, flush=True)
    if not ok:
        failures.append(what)


offered = {"text": ""}


class Engine(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.end_headers()
        self.wfile.write(offered["text"].encode())

    def log_message(self, *a):
        pass


server = ThreadingHTTPServer(("127.0.0.1", 0), Engine)
threading.Thread(target=server.serve_forever, daemon=True).start()
spec = importlib.util.spec_from_file_location("videowall", here.parent.parent / "videowall.py")
vw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vw)
vw.CONFIG_PATH, vw.LOG_DIR = work / "config.json", work / "logs"
vw.MOSAIC_DIR, vw.RECEIVER_DIR = work, work / "build"
vw.RECEIVER_PORT = 18096
vw.load_config()
vw.config["mosaic"] = {"enabled": True, "host": "127.0.0.1", "port": server.server_address[1]}
exe = work / "build" / "mosaic_receiver"


def offer(version, text):
    offered["text"] = text
    vw.receiver_state["update_failed"] = 0.0
    return vw.update_receiver({"available": True, "version": version, "files": [{"name": "mosaic_receiver", "bytes": len(text)}]})


def running():
    vw.receiver_state["last_start"] = 0
    return vw.start_receiver()


try:
    one, two = GOOD % "one", GOOD % "two"
    check(offer("v1", one) and running(), "a PC without a player gets it and runs it")
    pid = vw.receiver_state["proc"].pid
    check(offer("v2", BLOCKED) and exe.read_text() == one and vw.receiver_state["proc"].pid == pid and vw.receiver_call("GET", "/health"),
          "a new player the system won't start: the old one was never even stopped")
    check(vw.cfg("receiver_version") == "v1" and "keeps the old one" in vw.endpoint_state["receiver_update"], "and the engine is told why")
    offered["text"] = "not asked for again"
    check(vw.update_receiver({"available": True, "version": "v2", "files": [{"name": "mosaic_receiver", "bytes": 1}]}) and exe.read_text() == one, "it isn't tried again")

    check(offer("v3", SILENT) and exe.read_text() == SILENT, "a new player that starts is put in")
    vw.receiver_state["unproven"] = time.time() - 50
    vw.check_new_receiver()
    check(exe.read_text() == one and vw.cfg("receiver_version") == "v1" and running(), "it never came up: the old one is back and runs")
    check("old one is back" in vw.endpoint_state["receiver_update"], "and the engine is told")

    check(offer("v4", two) and exe.read_text() == two and running(), "a good one replaces it")
    vw.check_new_receiver()
    check(vw.receiver_state["unproven"] == 0 and vw.cfg("receiver_version") == "v4" and vw.endpoint_state["receiver_update"] == "", "and stays")
finally:
    vw.stop_receiver()
    shutil.rmtree(work, ignore_errors=True)
print("\n%s" % ("%d check(s) FAILED" % len(failures) if failures else "all checks passed"))
sys.exit(1 if failures else 0)
