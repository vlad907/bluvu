"""Stands in for yt-dlp in tests: prints what yt-dlp prints and writes a file where it would."""
import os, shutil, sys, time
a = sys.argv[1:]
url = a[-1]
vid = url.split("v=")[-1]
out = a[a.index("-P") + 1]
if vid == "FAILFAILFAI":
    print("ERROR: [youtube] FAILFAILFAI: Video unavailable", flush=True)
    sys.exit(1)
title = "Fake clip"
print("TITLE " + title, flush=True)
for p in (10.0, 55.5, 100.0):
    print(f"[download]  {p}% of   1.00MiB at  1.00MiB/s ETA 00:01", flush=True)
    time.sleep(float(os.environ.get("FAKE_STEP", "0.2")))
path = os.path.join(out, f"{title} [{vid}].mp4")
shutil.copyfile(os.environ["FAKE_CLIP"], path)
print("FILE " + path, flush=True)
