#!/usr/bin/env python3
"""Build route files for all of Cyprus (hiking and cycling routes from OpenStreetMap).

  python tools/fetch_cyprus.py                    # builds into routes/, numbered from 1
  python tools/fetch_cyprus.py --max-routes 40 --min-km 3

Writes routes/NNN.rte and routes/index.csv (id, kind, osm relation, name, km, points).
Elevation comes from Open Topo Data, whose public API allows 1000 requests a day (100 points each).
Routes are thinned to --max-points (default 1500, about 15 KB per route), so 40 routes take about
600 requests. Elevation is cached in routes/elevation_cache.json: if the limit is hit, run the same
command again the next day and it continues. Routes already built are skipped.
Needs internet access. Standard library only.
"""
import argparse
import csv
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fetch_route as fr  # noqa: E402

CYPRUS = (34.55, 32.20, 35.75, 34.65)   # south, west, north, east

# Well-known Cyprus trails (from tourism guides), as OpenStreetMap relation ids found by the Cyprus search.
POPULAR = [
    (2200289, "Aphrodite Nature Trail"), (2200314, "Adonis Nature Trail"), (4199105, "Artemis Trail"),
    (4199076, "Persephone Trail"), (4198163, "Caledonia Waterfall Trail"), (4200191, "Atalanti Trail"),
    (14460620, "Cedar Valley Trail"), (13958785, "Avakas Gorge Trail"), (14428718, "Cape Aspro"),
    (68529, "Kyparissia Nature Trail"), (4203272, "Smigies Nature Trail"), (14438609, "Madari Circular Trail"),
    (14435466, "Millomeris Nature Trail"), (9171501, "Venetian Bridges Trail"), (15089373, "Konnos Agioi Anargyroi"),
    (15089329, "Konnos Cyclops Cave"), (15089409, "Agioi Anargyroi Sea Caves"), (14438491, "Troodos Long Circular Walk"),
    (22214414, "Pissouri Red Route"), (15088205, "Stavrovouni Nature Trail"), (15088754, "Athalassa Park Trail"),
    (15082158, "Mantra tou Kampiou Circuit"), (16686526, "Kykkos Chrysorogiatissa Trail"),
    (14457100, "Protaras Konnos Profitis Ilias"), (14423764, "Lara Beach"), (15763789, "Governors Beach Hike"),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="routes")
    ap.add_argument("--max-routes", type=int, default=40)
    ap.add_argument("--min-km", type=float, default=2.0, help="skip routes shorter than this")
    ap.add_argument("--max-km", type=float, default=80.0, help="skip routes longer than this")
    ap.add_argument("--max-points", type=int, default=1500)
    ap.add_argument("--max-gap-m", type=float, default=300.0, help="skip routes whose ways do not join within this distance")
    ap.add_argument("--dataset", default="srtm30m", help="srtm30m (global), eudem25m (Europe) or openmeteo (faster)")
    ap.add_argument("--kinds", default="hiking,bicycle")
    ap.add_argument("--popular", action="store_true", help="only a list of well-known trails (about 26, much faster)")
    a = ap.parse_args()

    os.makedirs(a.out, exist_ok=True)
    cache_path = os.path.join(a.out, "elevation_cache.json")
    cache = json.load(open(cache_path)) if os.path.exists(cache_path) else {}
    fr.cache_save = lambda: json.dump(cache, open(cache_path, "w"))

    index_path = os.path.join(a.out, "index.csv")
    done = {}
    if os.path.exists(index_path):
        for r in csv.DictReader(open(index_path, newline="", encoding="utf-8")):
            done[int(r["osm_relation"])] = r

    cands = []
    for kind in ([] if a.popular else a.kinds.split(",")):
        for r in fr.list_routes(CYPRUS, kind):
            t = r.get("tags", {})
            cands.append((r["id"], kind, t.get("name") or t.get("ref") or f"osm{r['id']}"))
    if a.popular:
        cands = [(rid, "hiking", nm) for rid, nm in POPULAR]
    seen, uniq = set(), []
    for c in cands:
        if c[0] not in seen:
            seen.add(c[0])
            uniq.append(c)
    print(f"{len(uniq)} routes " + ("in the popular list" if a.popular else "found in Cyprus"))

    rows = list(done.values())
    next_id = max([int(r["id"]) for r in rows] + [0]) + 1
    fails = 0
    for rel, kind, name in uniq:
        if len(rows) >= a.max_routes:
            break
        if rel in done:
            continue
        path = os.path.join(a.out, f"{next_id:03d}.rte")
        try:
            nm, n, km = fr.build_relation(rel, path, next_id, name, a.dataset, a.max_points, cache, a.min_km, a.max_km, a.max_gap_m)
        except fr.Skip as e:
            print(f"skip {rel} {name}: {e}")
            continue
        except Exception as e:   # one bad relation must not stop the rest
            print(f"skip {rel} {name}: {e}")
            if "request failed" in str(e):
                fails += 1
                if fails >= 3:
                    print("Stopping: 3 routes in a row failed, the web services are not reachable or a daily limit was hit. Run again later.")
                    break
            continue
        fails = 0
        rows.append({"id": next_id, "kind": kind, "osm_relation": rel, "name": nm, "km": f"{km:.2f}", "points": n})
        print(f"{next_id:03d}  {kind:7s} {km:6.1f} km  {n:5d} pts  {nm}")
        next_id += 1
        with open(index_path, "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=["id", "kind", "osm_relation", "name", "km", "points"])
            w.writeheader()
            w.writerows(rows)
    print(f"done: {len(rows)} routes in {a.out}/")


if __name__ == "__main__":
    main()
