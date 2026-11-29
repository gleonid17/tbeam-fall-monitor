#!/usr/bin/env python3
"""Check that the C++ features (firmware) equal the Python features (training) on real windows.

  python tools/parity_test.py data/raw        (or data/synth_raw)

Takes windows from the recordings, runs both implementations and compares. Needs g++.
Run this on your real recordings once you have them: the model is only valid on the board if this passes.
"""
import glob
import os
import struct
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import fall_features as ff  # noqa: E402

TOL = 2e-3   # on scaled features (each is roughly 0..1)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "data", "synth_raw")
    files = sorted(glob.glob(os.path.join(folder, "*.bin")))
    if not files:
        sys.exit("no .bin files")
    rng = np.random.default_rng(1)
    wins, py = [], []
    acc_s = gyr_s = None
    for f in files:
        a, g, acc_s, gyr_s, hz = ff.load_bin(f)
        starts = list(range(0, len(a) - ff.WIN + 1, ff.STRIDE))
        for s in rng.choice(starts, size=min(6, len(starts)), replace=False):
            wins.append((a[s:s + ff.WIN], g[s:s + ff.WIN]))
            py.append(ff.window_features(a[s:s + ff.WIN], g[s:s + ff.WIN], acc_s, gyr_s))
    py = np.array(py)

    with tempfile.TemporaryDirectory() as tmp:
        binp = os.path.join(tmp, "windows.bin")
        with open(binp, "wb") as fh:
            fh.write(struct.pack("<ff", float(acc_s), float(gyr_s)))
            for a, g in wins:
                fh.write(np.ascontiguousarray(a, dtype="<i2").tobytes())
                fh.write(np.ascontiguousarray(g, dtype="<i2").tobytes())
        exe = os.path.join(tmp, "test_features")
        src_dir = os.path.join(HERE, "..", "firmware_features")
        subprocess.run(["g++", "-std=c++17", "-O1", "-o", exe, os.path.join(src_dir, "test_features.cpp")], check=True)
        out = subprocess.run([exe, binp], check=True, capture_output=True, text=True).stdout
    cpp = np.array([[float(x) for x in line.split()] for line in out.strip().splitlines()])
    if cpp.shape != py.shape:
        sys.exit(f"shape mismatch: python {py.shape}, c++ {cpp.shape}")
    diff = np.abs(cpp - py)
    print(f"{len(py)} windows compared, max abs difference {diff.max():.2e} (tolerance {TOL:g})")
    worst = diff.max(axis=0)
    for name, d in zip(ff.FEATURE_NAMES, worst):
        print(f"  {name:15s} {d:.2e}{'   <-- too large' if d > TOL else ''}")
    if diff.max() > TOL:
        sys.exit("PARITY FAILED")
    print("PARITY OK")


if __name__ == "__main__":
    main()
