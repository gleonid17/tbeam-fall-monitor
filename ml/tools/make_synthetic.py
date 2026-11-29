#!/usr/bin/env python3
"""Make FAKE logger files + labels.csv, with the same trial list as the checklist (105 trials).

This is only for testing the pipeline before the real data exists. The signals are crude imitations,
so any accuracy measured on them means nothing about real falls.

  python tools/make_synthetic.py data/synth_raw data/synth_labels.csv
"""
import csv
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from fall_features import HEADER_FMT, REC_DTYPE  # noqa: E402

FS = 100
ACC_S, GYR_S = 16 / 32768, 1024 / 32768
rng = np.random.default_rng(7)


def unit(v):
    return v / np.linalg.norm(v)


def stand_vec():
    return unit(np.array([0.0, 1.0, 0.0]) + rng.normal(0, 0.04, 3))


def rotate(v, deg):
    """Rotate v by deg about a random axis perpendicular to it."""
    k = unit(np.cross(v, rng.normal(size=3)))
    th = np.radians(deg)
    return v * np.cos(th) + np.cross(k, v) * np.sin(th) + k * np.dot(k, v) * (1 - np.cos(th))


def still(n, v, a_noise=0.012, g_noise=1.0):
    return v + rng.normal(0, a_noise, (n, 3)), rng.normal(0, g_noise, (n, 3))


def osc(n, v, freq, amp, g_amp, a_noise=0.05, g_noise=5):
    t = np.arange(n) / FS
    s = np.sin(2 * np.pi * freq * t)[:, None]
    a = v + amp * s * unit(v + rng.normal(0, 0.2, 3)) + rng.normal(0, a_noise, (n, 3))
    g = g_amp * np.cos(2 * np.pi * freq * t)[:, None] * unit(rng.normal(size=3)) + rng.normal(0, g_noise, (n, 3))
    return a, g


def concat(parts):
    return np.vstack([p[0] for p in parts]), np.vstack([p[1] for p in parts])


def impact(v_after, peak, n=4):
    a = np.outer(np.linspace(1, 0.4, n), unit(rng.normal(size=3))) * peak + v_after
    g = rng.normal(0, 150, (n, 3))
    return a, g


def fall(v, lying_deg=None, tumble=False):
    pre = osc(int(rng.uniform(5, 9) * FS), v, 1.8, 0.25, 30)
    ff_n = int(rng.uniform(0.08, 0.28) * FS)
    ffall = (v * rng.uniform(0.1, 0.4) + rng.normal(0, 0.1, (ff_n, 3)), rng.normal(0, 150 if not tumble else 300, (ff_n, 3)))
    lie = rotate(v, lying_deg if lying_deg is not None else rng.uniform(60, 110))
    imp = impact(lie, rng.uniform(3.0, 9.0))
    ring_n = int(0.5 * FS)
    decay = np.exp(-np.arange(ring_n) / 12.0)[:, None]
    ring = (lie + rng.normal(0, 0.5, (ring_n, 3)) * decay + rng.normal(0, 0.02, (ring_n, 3)), rng.normal(0, 60, (ring_n, 3)) * decay)
    rest = still(int(rng.uniform(14, 20) * FS), lie)
    return concat([pre, ffall, imp, ring, rest])


def walk(secs):
    v = stand_vec()
    return osc(int(secs * FS), v, rng.uniform(1.7, 2.1), rng.uniform(0.25, 0.5), rng.uniform(30, 60))


def run(secs):
    v = stand_vec()
    return osc(int(secs * FS), v, rng.uniform(2.6, 3.2), rng.uniform(1.0, 1.8), rng.uniform(80, 150), 0.2, 20)


def gen(code, secs):
    v = stand_vec()
    n = int(secs * FS)
    if code.startswith("FALL"):
        return fall(v)
    if code.startswith("THROW"):
        return fall(v, lying_deg=rng.uniform(30, 150), tumble=True)
    if code.startswith("BIKETIP"):
        return fall(v, lying_deg=rng.uniform(70, 100))
    if code == "WALK" or code == "BIKE-WALK":
        return walk(secs)
    if code == "WALK-FAST":
        return osc(n, v, 2.4, 0.6, 70)
    if code == "JOG":
        return run(secs)
    if code == "STAIRS":
        return osc(n, v, 1.6, 0.5, 40, 0.1, 10)
    if code in ("STAND", "SIT", "BIKE-STILL"):
        return still(n, v if code != "SIT" else rotate(v, rng.uniform(10, 25)), 0.015, 1.2)
    if code == "SIT-STAND":
        parts = []
        for _ in range(10):
            sv = rotate(v, rng.uniform(25, 45))
            parts += [still(int(1.5 * FS), v), osc(int(0.6 * FS), v, 1.0, 0.5, 60), still(int(1.5 * FS), sv)]
        return concat(parts)
    if code == "CHAIR-DROP":
        parts = []
        for _ in range(3):
            sv = rotate(v, rng.uniform(15, 40))
            parts += [still(int(2 * FS), v), osc(int(0.5 * FS), v, 1.5, 0.4, 50), impact(sv, rng.uniform(2.0, 3.8)), still(int(5 * FS), sv),
                      osc(int(0.8 * FS), sv, 1.0, 0.5, 60)]
        return concat(parts)
    if code == "LIE-DOWN":
        lv = rotate(v, rng.uniform(75, 100))
        return concat([still(5 * FS, v), osc(int(3 * FS), v, 0.5, 0.3, 50), still(5 * FS, lv), osc(int(3 * FS), lv, 0.5, 0.3, 50), still(int(secs * FS) - 16 * FS, v)])
    if code == "PICKUP":
        return concat([osc(int(2 * FS), rotate(v, rng.uniform(30, 70)), 0.7, 0.3, 60) for _ in range(int(secs / 2))])
    if code == "JUMP":
        parts = []
        for _ in range(5):
            parts += [still(int(1.4 * FS), v), impact(v, rng.uniform(2.0, 4.0), 3), osc(int(0.4 * FS), v, 3, 0.8, 100)]
        return concat(parts)
    if code in ("TURNS", "BIKE-CURVES", "BIKE-SHARP"):
        amp = 0.8 if code != "BIKE-CURVES" else 0.4
        return osc(n, rotate(v, rng.uniform(5, 25)), 0.8, amp, 120, 0.15, 25)
    if code == "STUMBLE":
        parts = []
        for _ in range(3):
            parts += [walk(3.0), impact(v, rng.uniform(1.8, 3.0), 3), osc(int(0.7 * FS), v, 3, 0.9, 150)]
        return concat(parts)
    if code.startswith("BIKE"):
        a, g = osc(n, rotate(v, rng.uniform(10, 40)), rng.uniform(1.0, 2.0), 0.35, 40, rng.uniform(0.25, 0.5), 30)
        for i in rng.integers(0, n - 5, int(secs / 8)):   # bumps and curbs
            a[i:i + 3] += unit(rng.normal(size=3)) * rng.uniform(1.5, 3.5)
            g[i:i + 3] += rng.normal(0, 150, (3, 3))
        if code == "BIKE-BRAKE":
            i = n // 3
            a[i:i + 40] += 0.5 * unit(rng.normal(size=3))
        return a, g
    if code == "TABLE":
        return concat([still(2 * FS, v), impact(rotate(v, 5), 1.8, 3), still(int(secs * FS) - 2 * FS - 3, rotate(v, 5))])
    raise ValueError(code)


def write_bin(path, a, g, trial):
    n = len(a)
    rec = np.zeros(n, dtype=REC_DTYPE)
    rec["t"] = (np.arange(n) * 1000 // FS + 1000).astype("<u4")
    rec["a"] = np.clip(np.round(a / ACC_S), -32768, 32767).astype("<i2")
    rec["g"] = np.clip(np.round(g / GYR_S), -32768, 32767).astype("<i2")
    head = struct.pack(HEADER_FMT, b"FALLLOG1", 1, FS, 16, 0, ACC_S, GYR_S, trial, 0)
    with open(path, "wb") as f:
        f.write(head + rec.tobytes())


FALLS = [("FALL-FWD", 2), ("FALL-BACK", 2), ("FALL-LEFT", 2), ("FALL-RIGHT", 2), ("FALL-KNEES", 2), ("FALL-TRIP", 1)]
ADLS = [("WALK", 60, 1), ("WALK-FAST", 45, 1), ("JOG", 30, 1), ("STAIRS", 45, 1), ("STAND", 60, 1), ("SIT", 60, 1), ("SIT-STAND", 45, 1),
        ("CHAIR-DROP", 30, 2), ("LIE-DOWN", 30, 1), ("PICKUP", 30, 1), ("JUMP", 20, 1), ("TURNS", 45, 1), ("STUMBLE", 30, 1)]
BIKE = [("BIKE-STRAIGHT", 60, 1), ("BIKE-FAST", 60, 1), ("BIKE-CURVES", 60, 1), ("BIKE-SHARP", 60, 2), ("BIKE-BRAKE", 60, 1),
        ("BIKE-STOPGO", 60, 1), ("BIKE-BUMPS", 60, 2), ("BIKE-STILL", 30, 1), ("BIKE-WALK", 45, 1)]


def main():
    outdir, labels = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    trials = []
    for person in ["R", "Ro", "G"]:
        for code, n in FALLS:
            trials += [(person, code, 30, "mattress")] * n
        for code, secs, n in ADLS:
            trials += [(person, code, secs, "floor")] * n
    trials += [("G", "TABLE", 20, "table")]
    trials += [("G", "THROW-SIDE", 25, "grass")] * 6 + [("G", "THROW-FWD", 25, "grass")] * 6
    for code, secs, n in BIKE:
        trials += [("G", code, secs, "bike path")] * n
    trials += [("G", "BIKETIP-L", 30, "grass")] * 3 + [("G", "BIKETIP-R", 30, "grass")] * 3
    with open(labels, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["file", "person", "activity", "surface", "quality", "notes"])
        for i, (person, code, secs, surface) in enumerate(trials, 1):
            a, g = gen(code, secs)
            name = f"t{i:04d}.bin"
            write_bin(os.path.join(outdir, name), a, g, i)
            w.writerow([name, person, code, surface, "GOOD", ""])
    print(f"{len(trials)} synthetic trials -> {outdir}, {labels}")


if __name__ == "__main__":
    main()
