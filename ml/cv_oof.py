"""Grouped 5-fold cross-validation by RECORDING for the fall classifier.
Same network and training recipe as train.py. Saves out-of-fold probabilities for later threshold/rule analysis.
usage: python cv_oof.py windows.npz out.npz seed
"""
import os, sys, random
import numpy as np
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "3")
import tensorflow as tf

FALL = ("FALL", "THROW", "BIKETIP")
INDOOR = ("CHAIR-DROP", "LIE-DOWN", "SIT", "SIT-STAND")   # out of scope for hiking and biking

path, out, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
d = np.load(path, allow_pickle=False)
X, y, fidx = d["X"], d["y"].astype(np.int32), d["file_idx"]
acts = list(d["activities"]); nf = len(acts)
isfall = np.array([a.startswith(FALL) for a in acts])
indoor = np.array([a in INDOOR for a in acts])

rng = random.Random(seed)
fold = np.zeros(nf, dtype=int)
for kind in (True, False):                       # stratify folds by fall / non-fall recordings
    idx = [i for i in range(nf) if isfall[i] == kind]
    rng.shuffle(idx)
    for j, i in enumerate(idx):
        fold[i] = j % 5

def build():
    m = tf.keras.Sequential([tf.keras.layers.Input(shape=(X.shape[1],)),
                             tf.keras.layers.Dense(16, activation="relu"),
                             tf.keras.layers.Dense(16, activation="relu"),
                             tf.keras.layers.Dense(1, activation="sigmoid")])
    m.compile(optimizer=tf.keras.optimizers.Adam(1e-3), loss="binary_crossentropy")
    return m

CAPS = [5, 10, 20]
TRAINSETS = ["all", "scope"]       # all = keep indoor negatives in training, scope = drop them
res = {}
for ts in TRAINSETS:
    for cap in CAPS:
        oof = np.full(len(y), np.nan)
        for f in range(5):
            tr_files = [i for i in range(nf) if fold[i] != f and not (ts == "scope" and indoor[i])]
            r2 = random.Random(seed * 100 + f)
            va_files = set()
            for kind in (True, False):
                idx = [i for i in tr_files if isfall[i] == kind]
                r2.shuffle(idx)
                va_files |= set(idx[:max(1, round(0.25 * len(idx)))])
            trm = np.isin(fidx, [i for i in tr_files if i not in va_files])
            vam = np.isin(fidx, list(va_files))
            tem = np.isin(fidx, [i for i in range(nf) if fold[i] == f])
            tf.keras.utils.set_random_seed(seed * 1000 + f)
            m = build()
            n1, n0 = int(y[trm].sum()), int((y[trm] == 0).sum())
            cw = {0: 1.0, 1: min(float(cap), n0 / max(1, n1))}
            m.fit(X[trm], y[trm], epochs=40, batch_size=32, validation_data=(X[vam], y[vam]), class_weight=cw,
                  callbacks=[tf.keras.callbacks.EarlyStopping(monitor="val_loss", patience=8, restore_best_weights=True)], verbose=0)
            oof[tem] = m.predict(X[tem], verbose=0).reshape(-1)
        res[f"{ts}_{cap}"] = oof
        print("done", ts, cap, flush=True)
np.savez(out, fold=fold, **res)
