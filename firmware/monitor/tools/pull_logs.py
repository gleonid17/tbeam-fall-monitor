#!/usr/bin/env python3
"""Download the logs from the board into the folder next to this script's parent (firmware/monitor).

Join the FallMonitor Wi-Fi first (password fall12345), then run:  pull_logs.bat
Saves log.csv and events.csv with a timestamp in the name, and keeps the board's copy.
"""
import os
import sys
import time
import urllib.request

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.4.1"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
stamp = time.strftime("%Y%m%d_%H%M%S")
for name in ("log.csv", "events.csv"):
    url = f"http://{HOST}/{name}"
    dest = os.path.join(OUT, f"board_{stamp}_{name}")
    try:
        with urllib.request.urlopen(url, timeout=60) as r, open(dest, "wb") as f:
            n = 0
            while True:
                b = r.read(65536)
                if not b:
                    break
                f.write(b)
                n += len(b)
        print(f"{name}: {n} bytes -> {os.path.normpath(dest)}")
    except Exception as e:
        print(f"{name}: failed ({e}). Is the PC joined to the FallMonitor Wi-Fi?")
