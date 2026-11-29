#!/usr/bin/env python3
"""Upload every .rte file in a folder to the board.

Join the PC to the board's Wi-Fi (FallMonitor / fall12345) first, then:
  python tools/upload_routes.py routes
  python tools/upload_routes.py routes --host 192.168.4.1
Same request as the web page's Upload button. Standard library only.
"""
import argparse
import glob
import json
import os
import urllib.request
import uuid


def upload(host, path):
    b = uuid.uuid4().hex
    body = (f'--{b}\r\nContent-Disposition: form-data; name="f"; filename="{os.path.basename(path)}"\r\n'
            "Content-Type: application/octet-stream\r\n\r\n").encode() + open(path, "rb").read() + f"\r\n--{b}--\r\n".encode()
    req = urllib.request.Request(f"http://{host}/route/upload", data=body,
                                 headers={"Content-Type": f"multipart/form-data; boundary={b}"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.loads(r.read().decode())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--host", default="192.168.4.1")
    a = ap.parse_args()
    files = sorted(glob.glob(os.path.join(a.folder, "*.rte")))
    if not files:
        raise SystemExit("no .rte files found")
    ok = 0
    for p in files:
        try:
            j = upload(a.host, p)
        except Exception as e:
            print(f"{os.path.basename(p)}: failed ({e})")
            continue
        print(f"{os.path.basename(p)}: " + (f"saved {j.get('name')}" if j.get("ok") else f"error {j.get('err')}"))
        ok += bool(j.get("ok"))
    print(f"{ok}/{len(files)} uploaded")


if __name__ == "__main__":
    main()
