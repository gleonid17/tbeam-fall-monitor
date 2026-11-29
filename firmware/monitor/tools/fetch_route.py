#!/usr/bin/env python3
"""Build a route file for the board straight from OpenStreetMap (SRS 5.1, steps 1 to 3).

  1. Find hiking or cycling routes in an area (prints id, ref and name):
       python tools/fetch_route.py --list --bbox 34.95,33.30,35.10,33.45 --kind hiking
  2. Build the route file from one of them:
       python tools/fetch_route.py --relation 1234567 --out route1.rte --id 1 --name "Troodos loop"

Geometry comes from OpenStreetMap through Overpass. Elevation comes from Open Topo Data, in batches of
100 points (public API: about 1 request per second, 1000 requests per day). The result is the same
.rte file as make_route.py writes; upload it from the board's page.

--bbox is south,west,north,east in degrees.
--dataset is the Open Topo Data dataset: srtm30m (global, default) or eudem25m (Europe), or
"openmeteo" to use the Open-Meteo elevation API instead (faster, no one-per-second limit).
Needs internet access. Standard library only.
"""
import argparse
import json
import math
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_route  # noqa: E402

OVERPASS = "https://overpass-api.de/api/interpreter"
TOPO = "https://api.opentopodata.org/v1/"
UA = {"User-Agent": "tbeam-fall-monitor-route-builder/1.0 (student project)"}
BATCH = 100
OPENMETEO_DOWN = False   # set after the first Open-Meteo failure: the rest of the run uses Open Topo Data


def http(url, data=None, tries=4, retry_429=True):
    last = None
    for k in range(tries):
        try:
            req = urllib.request.Request(url, data=data, headers=UA)
            with urllib.request.urlopen(req, timeout=90) as r:
                return json.loads(r.read().decode("utf-8"))
        except urllib.error.HTTPError as e:
            try:
                body = e.read().decode("utf-8", "replace")[:200]
            except Exception:
                body = ""
            last = f"HTTP {e.code} {body}"
            if e.code == 400 or (e.code == 429 and not retry_429):   # retrying will not help
                break
            time.sleep(2 * (k + 1))
        except (urllib.error.URLError, TimeoutError, json.JSONDecodeError) as e:
            last = e
            time.sleep(2 * (k + 1))
    raise RuntimeError(f"request failed after {tries} tries: {last}")


def overpass(query):
    return http(OVERPASS, data=urllib.parse.urlencode({"data": query}).encode())


def list_routes(bbox, kind):
    s, w, n, e = bbox
    q = f'[out:json][timeout:60];relation["route"="{kind}"]({s},{w},{n},{e});out tags;'
    return overpass(q).get("elements", [])


def relation_segments(rel_id):
    q = f"[out:json][timeout:60];relation({rel_id});out geom;"
    els = overpass(q).get("elements", [])
    if not els:
        raise RuntimeError(f"relation {rel_id} not found")
    segs = []
    for m in els[0].get("members", []):
        if m.get("type") == "way" and m.get("geometry"):
            pts = [(g["lat"], g["lon"]) for g in m["geometry"] if g]
            if len(pts) >= 2:
                segs.append(pts)
    name = els[0].get("tags", {}).get("name", "")
    return segs, name


def hav(a, b):
    return make_route.hav(a, b)


def stitch_pieces(segs, join_m=3.0):
    """Join the ways of a relation. Returns (pieces, gaps): each piece is a continuous line, gaps are the
    distances (m) where the next way did not touch the line so far and a new piece was started."""
    segs = [list(s) for s in segs]
    pieces = [segs.pop(0)]
    gaps = []
    while segs:
        best = None   # (distance, index, at_end, reverse)
        for i, s in enumerate(segs):
            for at_end, ref in ((True, pieces[-1][-1]), (False, pieces[0][0])):
                for rev, p in ((False, s[0]), (True, s[-1])):
                    d = hav(ref, p)
                    if best is None or d < best[0]:
                        best = (d, i, at_end, rev)
        d, i, at_end, rev = best
        s = segs.pop(i)
        joined = d <= join_m
        if at_end:
            s = s[::-1] if rev else s
            if joined:
                pieces[-1].extend(s[1:])
            else:
                pieces.append(s)
        else:
            s = s if rev else s[::-1]      # make s end where the first piece starts
            if joined:
                pieces[0] = s[:-1] + pieces[0]
            else:
                pieces.insert(0, s)
        if not joined:
            gaps.append(d)
    return pieces, gaps


def stitch(segs, join_m=3.0):
    """Join the ways into one line (gaps are bridged by a straight line). Returns (points, gaps_in_metres)."""
    pieces, gaps = stitch_pieces(segs, join_m)
    return [p for piece in pieces for p in piece], gaps


def piece_km(piece):
    return sum(hav(piece[i], piece[i + 1]) for i in range(len(piece) - 1)) / 1000


def elevations_openmeteo(part):
    """Open-Meteo elevation API: up to 100 points per request, no one-per-second wait (Copernicus 90 m data)."""
    la = ",".join(f"{p[0]:.6f}" for p in part)
    lo = ",".join(f"{p[1]:.6f}" for p in part)
    j = http(f"https://api.open-meteo.com/v1/elevation?latitude={la}&longitude={lo}", retry_429=False)
    return j.get("elevation", [])


def elevations(pts, dataset, cache=None):
    """Elevation per point. cache is an optional dict {"lat,lon": elevation} so that a rerun after an
    interruption (or after the daily request limit) does not ask for the same points again."""
    key = lambda p: f"{dataset}:{p[0]:.6f},{p[1]:.6f}"
    todo = [p for p in pts if cache is None or key(p) not in cache]
    got = {}
    for i in range(0, len(todo), BATCH):
        part = todo[i:i + BATCH]
        global OPENMETEO_DOWN
        res = None
        if dataset == "openmeteo" and not OPENMETEO_DOWN:
            try:
                res = [{"elevation": v} for v in elevations_openmeteo(part)]
            except RuntimeError as e:
                OPENMETEO_DOWN = True
                print(f"  Open-Meteo failed ({str(e)[:140]}); using Open Topo Data (slower) for the rest of this run")
                time.sleep(1.1)
        if res is None:
            ds = "srtm30m" if dataset == "openmeteo" else dataset
            loc = "|".join(f"{p[0]:.6f},{p[1]:.6f}" for p in part)
            res = http(f"{TOPO}{ds}?locations={urllib.parse.quote(loc, safe=',|')}").get("results", [])
        if len(res) != len(part):
            raise RuntimeError("the elevation service returned the wrong number of points")
        for p, r in zip(part, res):
            got[key(p)] = r.get("elevation")
        if cache is not None:
            cache.update(got)
            if cache_save:
                cache_save()
        if i + BATCH < len(todo):
            time.sleep(0.3 if dataset == "openmeteo" else 1.1)   # Open Topo Data public limit is 1 request per second
    return [(cache[key(p)] if cache is not None and key(p) in cache else got.get(key(p))) for p in pts]


cache_save = None


class Skip(Exception):
    """The route is not usable (wrong length or broken geometry); nothing was written."""


def build_relation(rel_id, out_path, route_id, name, dataset="srtm30m", max_points=make_route.MAX_POINTS, cache=None,
                   min_km=0.0, max_km=1e9, max_gap_m=1e9, largest_piece=False):
    """Whole pipeline for one relation. Returns (name, npoints, km)."""
    segs, osm_name = relation_segments(rel_id)
    if not segs:
        raise RuntimeError("the relation has no way geometry")
    pieces, gaps = stitch_pieces(segs)
    if largest_piece and len(pieces) > 1:
        pts = max(pieces, key=piece_km)
        print(f"  {len(pieces)} separate pieces; keeping the longest ({piece_km(pts):.1f} km), dropping the rest")
        gaps = []
    else:
        pts = [p for piece in pieces for p in piece]
    if gaps:
        print(f"  WARNING: {len(gaps)} gap(s) between ways, largest {max(gaps):.0f} m (bridged by a straight line)")
    if gaps and max(gaps) > max_gap_m:
        raise Skip(f"broken geometry, a gap of {max(gaps):.0f} m between ways")
    km0 = sum(hav(pts[i], pts[i + 1]) for i in range(len(pts) - 1)) / 1000
    if km0 < min_km or km0 > max_km:
        raise Skip(f"{km0:.1f} km is outside {min_km:g} to {max_km:g} km")
    pts = make_route.thin([(p[0], p[1], 0.0, True) for p in pts], max_points)
    ele, missing = fill_missing(elevations(pts, dataset, cache))
    if missing:
        print(f"  WARNING: {missing} point(s) had no elevation, nearest known value used")
    pts = [(p[0], p[1], e, True) for p, e in zip(pts, ele)]
    name = name or osm_name or f"osm{rel_id}"
    data = make_route.build(pts, route_id, name)
    with open(out_path, "wb") as f:
        f.write(data)
    km = sum(hav(pts[i], pts[i + 1]) for i in range(len(pts) - 1)) / 1000
    return name, len(pts), km


def fill_missing(ele):
    """Replace null elevations (outside the dataset) by the nearest known value."""
    known = [i for i, v in enumerate(ele) if v is not None]
    if not known:
        raise RuntimeError("no elevation data for this area; try another --dataset")
    res = list(ele)
    for i, v in enumerate(res):
        if v is None:
            j = min(known, key=lambda k: abs(k - i))
            res[i] = ele[j]
    return res, len(ele) - len(known)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="list routes in --bbox")
    ap.add_argument("--bbox", help="south,west,north,east")
    ap.add_argument("--kind", default="hiking", choices=["hiking", "bicycle"])
    ap.add_argument("--relation", type=int, help="OpenStreetMap relation id")
    ap.add_argument("--out", help="output .rte file")
    ap.add_argument("--id", type=int, default=1)
    ap.add_argument("--name", default="")
    ap.add_argument("--dataset", default="srtm30m")
    ap.add_argument("--max-points", type=int, default=make_route.MAX_POINTS)
    ap.add_argument("--largest-piece", action="store_true", help="if the ways do not all join, keep only the longest connected piece")
    a = ap.parse_args()

    if a.list:
        if not a.bbox:
            sys.exit("--list needs --bbox south,west,north,east")
        bbox = [float(x) for x in a.bbox.split(",")]
        if len(bbox) != 4:
            sys.exit("--bbox needs four numbers")
        for r in list_routes(bbox, a.kind):
            t = r.get("tags", {})
            print(f'{r["id"]}\t{t.get("ref", "")}\t{t.get("name", "")}')
        return

    if not a.relation or not a.out:
        sys.exit("need --relation and --out (or use --list)")
    name, n, km = build_relation(a.relation, a.out, a.id, a.name, a.dataset, a.max_points, largest_piece=a.largest_piece)
    print(f"{a.out}: {name}, {n} points, {km:.2f} km")


if __name__ == "__main__":
    main()
