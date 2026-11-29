"""Window features for fall detection. The C++ twin is firmware_features/fall_features.h:
keep the two in step (tools/parity_test.py checks they give the same numbers).

Sampling: 100 Hz. A window is 4 s (400 samples), moved on by 1 s.
Inputs are the raw int16 values from the logger plus its two scale factors, so the board
and the laptop start from exactly the same numbers.
"""
import struct
import numpy as np

FS = 100
WIN = 400        # 4 s
STRIDE = 100     # 1 s
POST = 100       # last 1 s of the window: "is the person still after the impact?"
HEAD = 100       # first 1 s of the window: orientation before the event
FREEFALL_G = 0.6  # |a| below this counts as free fall

FEATURE_NAMES = [
    "amag_max", "amag_min", "amag_mean", "amag_std", "freefall_ms", "jerk_max",
    "gmag_max", "gmag_mean", "post_amag_std", "post_gmag_mean",
    "pitch_last", "roll_last", "tilt_change",
]
NFEAT = len(FEATURE_NAMES)
# Fixed divisors (no fitted scaler to ship to the board). Keep equal to fall_features.h.
SCALES = np.array([8.0, 2.0, 2.0, 2.0, 500.0, 4.0, 1000.0, 300.0, 1.0, 300.0, 90.0, 180.0, 180.0], dtype=np.float32)

HEADER_FMT = "<8sHHHHffII"
HEADER_SIZE = struct.calcsize(HEADER_FMT)
REC_DTYPE = np.dtype([("t", "<u4"), ("a", "<i2", 3), ("g", "<i2", 3)])


def load_bin(path):
    """Read a logger file. Returns (a_raw[n,3] int16, g_raw[n,3] int16, acc_scale, gyr_scale, hz)."""
    data = open(path, "rb").read()
    magic, ver, hz, rec_size, _r, acc_s, gyr_s, trial, _p = struct.unpack(HEADER_FMT, data[:HEADER_SIZE])
    if magic != b"FALLLOG1" or rec_size != 16:
        raise ValueError(f"{path}: not a FALLLOG1 file")
    body = data[HEADER_SIZE:]
    n = len(body) // 16
    rec = np.frombuffer(body[: n * 16], dtype=REC_DTYPE)
    return rec["a"].copy(), rec["g"].copy(), np.float32(acc_s), np.float32(gyr_s), hz


def _angle_deg(u, v):
    """Angle between two 3-vectors via atan2(|cross|, dot): accurate for small angles too."""
    cx = u[1] * v[2] - u[2] * v[1]
    cy = u[2] * v[0] - u[0] * v[2]
    cz = u[0] * v[1] - u[1] * v[0]
    cross = np.float32(np.sqrt(cx * cx + cy * cy + cz * cz))
    dot = np.float32(u[0] * v[0] + u[1] * v[1] + u[2] * v[2])
    return np.float32(np.degrees(np.arctan2(cross, dot)))


def window_features(a_raw, g_raw, acc_s, gyr_s):
    """a_raw, g_raw: int16 arrays of shape (WIN, 3). Returns float32 vector of NFEAT scaled features."""
    assert a_raw.shape == (WIN, 3) and g_raw.shape == (WIN, 3)
    a = a_raw.astype(np.float32) * np.float32(acc_s)   # g
    g = g_raw.astype(np.float32) * np.float32(gyr_s)   # deg/s
    amag = np.sqrt((a * a).sum(axis=1)).astype(np.float32)
    gmag = np.sqrt((g * g).sum(axis=1)).astype(np.float32)

    f = np.zeros(NFEAT, dtype=np.float32)
    f[0] = amag.max()
    f[1] = amag.min()
    f[2] = amag.mean(dtype=np.float32)
    f[3] = amag.std(dtype=np.float32)
    f[4] = np.float32((amag < FREEFALL_G).sum() * (1000.0 / FS))
    f[5] = np.abs(np.diff(amag)).max()
    f[6] = gmag.max()
    f[7] = gmag.mean(dtype=np.float32)
    f[8] = amag[WIN - POST:].std(dtype=np.float32)
    f[9] = gmag[WIN - POST:].mean(dtype=np.float32)
    m0 = a[:HEAD].mean(axis=0, dtype=np.float32)
    m1 = a[WIN - POST:].mean(axis=0, dtype=np.float32)
    f[10] = np.float32(np.degrees(np.arctan2(-m1[0], np.sqrt(m1[1] * m1[1] + m1[2] * m1[2]))))
    f[11] = np.float32(np.degrees(np.arctan2(m1[1], m1[2])))
    f[12] = _angle_deg(m0, m1)
    return (f / SCALES).astype(np.float32)


def windows_from_recording(a_raw, g_raw, acc_s, gyr_s):
    """Yield (start_index, feature_vector) for each full window."""
    n = len(a_raw)
    for s in range(0, n - WIN + 1, STRIDE):
        yield s, window_features(a_raw[s:s + WIN], g_raw[s:s + WIN], acc_s, gyr_s)


def impact_index(a_raw, acc_s):
    """Sample index of the largest |a| in the recording (the impact of the fall)."""
    a = a_raw.astype(np.float32) * np.float32(acc_s)
    amag = np.sqrt((a * a).sum(axis=1))
    return int(amag.argmax()), float(amag.max())


def label_window(start, impact_idx):
    """FALL=1 when the impact sits 0.5-3.0 s into the window (so >=1 s of 'after' is visible).
    NOT FALL=0 when the impact is outside the window. None = ambiguous, left out of training."""
    pos = impact_idx - start
    if 0.5 * FS <= pos <= 3.0 * FS:
        return 1
    if 0 <= pos < WIN:
        return None
    return 0
