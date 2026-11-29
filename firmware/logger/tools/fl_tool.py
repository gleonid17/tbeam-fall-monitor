#!/usr/bin/env python3
"""Laptop-side tool for the EPL428 fall logger.

  python tools/fl_tool.py ls                  list files on the board
  python tools/fl_tool.py pull                copy all files to data/raw, verify, decode to data/csv
  python tools/fl_tool.py pull --delete       same, then delete from the board (only files that verified OK)
  python tools/fl_tool.py check data/raw/t0001.bin   decode one file offline and print quality checks
  python tools/fl_tool.py labels              (re)create data/labels.csv with one row per pulled trial
  python tools/fl_tool.py status | df

Needs: pip install pyserial numpy
Close the PlatformIO serial monitor first (only one program can use the port).
"""
import argparse
import csv
import os
import struct
import sys
import time

import numpy as np

HEADER_FMT = "<8sHHHHffII"
HEADER_SIZE = struct.calcsize(HEADER_FMT)  # 32
REC_DTYPE = np.dtype([("t", "<u4"), ("a", "<i2", 3), ("g", "<i2", 3)])  # 16 bytes
assert HEADER_SIZE == 32 and REC_DTYPE.itemsize == 16

RAW_DIR = os.path.join("data", "raw")
CSV_DIR = os.path.join("data", "csv")
LABELS = os.path.join("data", "labels.csv")


# ---------------- serial protocol (works with any object that has read/readline/write) ----------------
def open_port(port=None):
    import serial
    from serial.tools import list_ports

    if port is None:
        cands = [p for p in list_ports.comports() if p.vid == 0x303A] or list(list_ports.comports())
        if not cands:
            sys.exit("No serial port found. Is the board plugged in?")
        port = cands[0].device
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 3
    ser.dtr = False   # do not toggle reset lines when opening the port
    ser.rts = False
    ser.open()
    time.sleep(0.2)
    ser.reset_input_buffer()
    print(f"[port] {port}")
    return ser


def send(ser, cmd):
    ser.write((cmd + "\n").encode())


def read_until_line(ser, prefix, tries=50):
    for _ in range(tries):
        line = ser.readline().decode(errors="replace").strip()
        if line.startswith(prefix):
            return line
        if line.startswith("ERR"):
            raise RuntimeError(line)
    raise RuntimeError(f"no '{prefix}' reply from board")


def cmd_ls(ser):
    send(ser, "ls")
    files = []
    for _ in range(500):
        line = ser.readline().decode(errors="replace").strip()
        if line == "END":
            return files
        if line.startswith("FILE "):
            _, name, size = line.split()
            files.append((name, int(size)))
        elif line.startswith("ERR"):
            raise RuntimeError(line)
    raise RuntimeError("ls did not finish")


def cmd_get(ser, name):
    send(ser, f"get {name}")
    line = read_until_line(ser, "SIZE ")
    size = int(line.split()[1])
    data = b""
    while len(data) < size:
        chunk = ser.read(size - len(data))
        if not chunk:
            raise RuntimeError(f"timeout after {len(data)}/{size} bytes")
        data += chunk
    sline = read_until_line(ser, "SUM ")
    board_sum = int(sline.split()[1])
    pc_sum = sum(data) & 0xFFFFFFFF
    return data, board_sum == pc_sum


# ---------------- decoding and checks ----------------
def decode(data):
    if len(data) < HEADER_SIZE:
        raise ValueError("file shorter than header")
    magic, ver, hz, rec_size, _r, acc_s, gyr_s, trial, _p = struct.unpack(HEADER_FMT, data[:HEADER_SIZE])
    if magic != b"FALLLOG1" or rec_size != 16:
        raise ValueError("not a FALLLOG1 file")
    body = data[HEADER_SIZE:]
    n = len(body) // 16
    rec = np.frombuffer(body[: n * 16], dtype=REC_DTYPE)
    return dict(hz=hz, acc_s=acc_s, gyr_s=gyr_s, trial=trial, rec=rec, extra_bytes=len(body) - n * 16)


def to_physical(d):
    rec = d["rec"]
    t = rec["t"].astype(np.int64)
    t = (t - t[0]) / 1000.0
    a = rec["a"].astype(np.float64) * d["acc_s"]   # g
    g = rec["g"].astype(np.float64) * d["gyr_s"]   # deg/s
    return t, a, g


def quality(d):
    """Return (list of text lines, ok flag)."""
    rec = d["rec"]
    lines, ok = [], True
    n = len(rec)
    if n < 10:
        return [f"only {n} rows"], False
    t, a, g = to_physical(d)
    dt = np.diff(rec["t"].astype(np.int64))
    period = 1000.0 / d["hz"]
    dur = t[-1]
    mag = np.linalg.norm(a, axis=1)
    sat = int(np.sum(np.abs(rec["a"]) >= 32767) + np.sum(np.abs(rec["g"]) >= 32767))
    big_gaps = int(np.sum(dt > 2.5 * period))
    rate = (n - 1) / dur if dur > 0 else 0
    lines.append(f"rows={n}  duration={dur:.1f}s  rate={rate:.1f}Hz (target {d['hz']})  max_gap={dt.max()}ms  gaps>{2.5*period:.0f}ms={big_gaps}")
    lines.append(f"|a| min={mag.min():.2f}g  max={mag.max():.2f}g  median={np.median(mag):.2f}g  saturated_samples={sat}")
    if abs(rate - d["hz"]) > 0.05 * d["hz"]:
        lines.append("WARN: sample rate is off target")
        ok = False
    if big_gaps > 0.01 * n:
        lines.append("WARN: many timing gaps")
        ok = False
    if sat:
        lines.append("WARN: sensor saturated")
    if not (0.7 < np.median(mag) < 1.6):
        lines.append("WARN: median |a| is not near 1 g, check scale/wiring")
        ok = False
    if d["extra_bytes"]:
        lines.append(f"WARN: {d['extra_bytes']} stray bytes at end")
    return lines, ok


def write_csv(d, path):
    t, a, g = to_physical(d)
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t_s", "ax_g", "ay_g", "az_g", "gx_dps", "gy_dps", "gz_dps"])
        for i in range(len(t)):
            w.writerow([f"{t[i]:.3f}", f"{a[i,0]:.4f}", f"{a[i,1]:.4f}", f"{a[i,2]:.4f}",
                        f"{g[i,0]:.2f}", f"{g[i,1]:.2f}", f"{g[i,2]:.2f}"])


# ---------------- commands ----------------
def do_pull(ser, delete):
    os.makedirs(RAW_DIR, exist_ok=True)
    os.makedirs(CSV_DIR, exist_ok=True)
    files = cmd_ls(ser)
    bins = [(n, s) for n, s in files if n.endswith(".bin")]
    print(f"{len(bins)} file(s) on board")
    good, bad = [], []
    for name, size in bins:
        data, sum_ok = cmd_get(ser, name)
        base = os.path.basename(name)
        raw_path = os.path.join(RAW_DIR, base)
        with open(raw_path, "wb") as f:
            f.write(data)
        verified = sum_ok and len(data) == size
        try:
            d = decode(data)
            lines, q_ok = quality(d)
            write_csv(d, os.path.join(CSV_DIR, base.replace(".bin", ".csv")))
        except Exception as e:  # noqa
            lines, q_ok, verified = [f"decode failed: {e}"], False, False
        status = "OK " if verified and q_ok else ("CHECK" if verified else "BAD ")
        print(f"[{status}] {base}  {size} bytes, checksum {'ok' if sum_ok else 'MISMATCH'}")
        for ln in lines:
            print("        " + ln)
        (good if verified else bad).append(name)
    if delete:
        for name in good:   # only files whose copy on the laptop verified
            send(ser, f"del {name}")
            read_until_line(ser, "OK")
        print(f"deleted {len(good)} file(s) from the board; kept {len(bad)} that did not verify")
    make_labels()


def make_labels():
    os.makedirs("data", exist_ok=True)
    existing = {}
    if os.path.exists(LABELS):
        with open(LABELS, newline="") as f:
            for row in csv.DictReader(f):
                existing[row["file"]] = row
    files = sorted(x for x in os.listdir(RAW_DIR) if x.endswith(".bin")) if os.path.isdir(RAW_DIR) else []
    cols = ["file", "person", "activity", "surface", "quality", "notes"]
    with open(LABELS, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for fn in files:
            w.writerow(existing.get(fn, {"file": fn, "person": "", "activity": "", "surface": "", "quality": "", "notes": ""}))
    print(f"[labels] {LABELS}: {len(files)} rows (fill in person, activity, surface, quality=GOOD/BAD)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["ls", "pull", "check", "labels", "status", "df"])
    ap.add_argument("arg", nargs="?")
    ap.add_argument("--delete", action="store_true")
    ap.add_argument("--port")
    a = ap.parse_args()

    if a.command == "check":
        if not a.arg:
            sys.exit("usage: check <file.bin>")
        with open(a.arg, "rb") as f:
            d = decode(f.read())
        lines, ok = quality(d)
        print("\n".join(lines))
        print("RESULT:", "OK" if ok else "CHECK")
        return
    if a.command == "labels":
        make_labels()
        return
    ser = open_port(a.port)
    if a.command == "ls":
        for n, s in cmd_ls(ser):
            print(f"{n}  {s} bytes")
    elif a.command == "pull":
        do_pull(ser, a.delete)
    elif a.command in ("status", "df"):
        send(ser, a.command)
        print(ser.readline().decode(errors="replace").strip())


if __name__ == "__main__":
    main()
