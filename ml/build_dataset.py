#!/usr/bin/env python3
"""Turn logger recordings + labels.csv into labelled windows.

  python build_dataset.py data/raw data/labels.csv data/windows.npz [--exclude-sim]

labels.csv columns: file, person, activity, surface, quality, notes   (written by tools/fl_tool.py)
  * rows with quality BAD, or no activity, are skipped
  * activity codes FALL-*, THROW-*, BIKETIP-* are fall recordings: the impact is found automatically and
    windows with the impact 0.5-3 s from their start are FALL, windows without it are NOT FALL
  * every other activity is NOT FALL
  * --exclude-sim leaves out THROW-* and BIKETIP-* (simulated, not on-body)
"""
import argparse
import csv
import os
from collections import Counter

import numpy as np

import fall_features as ff

FALL_PREFIX = ("FALL", "THROW", "BIKETIP")
SIM_PREFIX = ("THROW", "BIKETIP")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("raw_dir")
    ap.add_argument("labels")
    ap.add_argument("out", nargs="?", default="data/windows.npz")
    ap.add_argument("--exclude-sim", action="store_true")
    a = ap.parse_args()

    X, y, fi, st = [], [], [], []
    files, persons, acts = [], [], []
    skipped, warn = Counter(), []
    with open(a.labels, newline="") as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        act = (r.get("activity") or "").strip().upper()
        if not act:
            skipped["no activity"] += 1
            continue
        if (r.get("quality") or "").strip().upper() == "BAD":
            skipped["marked BAD"] += 1
            continue
        if a.exclude_sim and act.startswith(SIM_PREFIX):
            skipped["simulated (excluded)"] += 1
            continue
        path = os.path.join(a.raw_dir, r["file"])
        if not os.path.exists(path):
            skipped["file missing"] += 1
            warn.append(f"{r['file']}: file not found")
            continue
        ar, gr, acc_s, gyr_s, hz = ff.load_bin(path)
        if hz != ff.FS:
            raise SystemExit(f"{r['file']}: sample rate {hz}, expected {ff.FS}")
        if len(ar) < ff.WIN:
            skipped["too short"] += 1
            continue
        is_fall = act.startswith(FALL_PREFIX)
        imp = None
        if is_fall:
            imp, peak = ff.impact_index(ar, acc_s)
            if peak < 2.0:
                warn.append(f"{r['file']} ({act}): largest |a| is only {peak:.1f} g, no clear impact. Check this recording.")
        idx = len(files)
        files.append(r["file"]); persons.append((r.get("person") or "").strip()); acts.append(act)
        for s, feat in ff.windows_from_recording(ar, gr, acc_s, gyr_s):
            lab = ff.label_window(s, imp) if is_fall else 0
            if lab is None:
                continue
            X.append(feat); y.append(lab); fi.append(idx); st.append(s)

    X = np.array(X, dtype=np.float32)
    y = np.array(y, dtype=np.int8)
    np.savez_compressed(a.out, X=X, y=y, file_idx=np.array(fi, dtype=np.int32), start=np.array(st, dtype=np.int32),
                        files=np.array(files), persons=np.array(persons), activities=np.array(acts))
    print(f"{len(files)} recordings -> {len(y)} windows: FALL {int((y == 1).sum())}, NOT FALL {int((y == 0).sum())}")
    if skipped:
        print("skipped:", dict(skipped))
    for w in warn:
        print("WARNING:", w)


if __name__ == "__main__":
    main()
