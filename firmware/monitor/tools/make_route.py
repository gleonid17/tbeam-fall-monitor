#!/usr/bin/env python3
"""Build a route file for the board from a GPX or CSV file.

  python tools/make_route.py trail.gpx route1.rte --id 1 --name "Troodos loop"
  python tools/make_route.py points.csv route2.rte --id 2 --name "Park"      (lines: lat,lon[,elevation_m])

Then open the board's page on the phone and upload the .rte file.
GPX files from sites such as Waymarked Trails or OpenStreetMap exports usually include elevation.
If a point has no elevation it is stored as 0 and a warning is printed (elevation gain will be wrong).
"""
import argparse
import csv
import math
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

MAX_POINTS = 5000


def read_points(path):
    pts = []
    if path.lower().endswith(".gpx"):
        root = ET.parse(path).getroot()
        for el in root.iter():
            tag = el.tag.split("}")[-1]
            if tag in ("trkpt", "rtept"):
                ele = 0.0
                for ch in el:
                    if ch.tag.split("}")[-1] == "ele":
                        ele = float(ch.text)
                pts.append((float(el.get("lat")), float(el.get("lon")), ele, any(ch.tag.split("}")[-1] == "ele" for ch in el)))
    else:
        with open(path, newline="") as f:
            for row in csv.reader(f):
                if not row or row[0].strip().startswith("#"):
                    continue
                try:
                    lat, lon = float(row[0]), float(row[1])
                except ValueError:
                    continue   # header line
                has = len(row) > 2 and row[2].strip() != ""
                pts.append((lat, lon, float(row[2]) if has else 0.0, has))
    return pts


def hav(a, b):
    R = 6371000.0
    p1, p2 = math.radians(a[0]), math.radians(b[0])
    dphi, dl = p2 - p1, math.radians(b[1] - a[1])
    h = math.sin(dphi / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * R * math.asin(math.sqrt(h))


def thin(pts, max_points):
    """Drop points closer than a minimum spacing, growing it until the route fits."""
    spacing = 2.0
    out = pts
    while len(out) > max_points:
        spacing *= 1.5
        out = [pts[0]]
        for p in pts[1:-1]:
            if hav(out[-1], p) >= spacing:
                out.append(p)
        out.append(pts[-1])
    return out


def build(pts, route_id, name):
    body = b"".join(struct.pack("<iih", round(p[0] * 1e6), round(p[1] * 1e6), round(p[2])) for p in pts)
    lats = [round(p[0] * 1e6) for p in pts]
    lons = [round(p[1] * 1e6) for p in pts]
    nm = name.encode("utf-8")[:23].ljust(24, b"\0")
    head = struct.pack("<4sHHiiii24sI", b"RTE1", route_id, len(pts), min(lats), min(lons), max(lats), max(lons), nm, zlib.crc32(body) & 0xFFFFFFFF)
    assert len(head) == 52
    return head + body


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("infile")
    ap.add_argument("outfile")
    ap.add_argument("--id", type=int, default=1)
    ap.add_argument("--name", default="route")
    a = ap.parse_args()
    pts = read_points(a.infile)
    if len(pts) < 2:
        sys.exit("need at least 2 points")
    if not all(p[3] for p in pts):
        print("WARNING: some points have no elevation (stored as 0)")
    pts = thin(pts, MAX_POINTS)
    data = build(pts, a.id, a.name)
    open(a.outfile, "wb").write(data)
    length = sum(hav(pts[i], pts[i + 1]) for i in range(len(pts) - 1))
    print(f"{a.outfile}: {len(pts)} points, {length/1000:.2f} km, {len(data)} bytes")


if __name__ == "__main__":
    main()
