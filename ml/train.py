#!/usr/bin/env python3
"""Train, evaluate and export the fall classifier (course lab pipeline: small dense network, TFLite Micro).

  python train.py data/windows.npz out/                       split by recording 60/20/20
  python train.py data/windows.npz out/ --holdout-person Ro   test on one person who is never trained on

Network (lab architecture, different input size): 13 inputs -> 16 ReLU -> 16 ReLU -> 1 sigmoid. FALL when output >= 0.5.
Outputs in out/: classifier_float32.tflite, model_data.cc, training_report.json, desktop_predictions.csv,
history.json, confusion_matrix.png
"""
import argparse
import csv
import json
import os
import platform
import random

import numpy as np

import fall_features as ff

FALL_PREFIX = ("FALL", "THROW", "BIKETIP")


def split_files(files, persons, acts, holdout_person, seed):
    """Split by recording (never by window). Returns dict file_index -> 'train'|'val'|'test'."""
    rng = random.Random(seed)
    n = len(files)
    kind = ["fall" if acts[i].startswith(FALL_PREFIX) else "nonfall" for i in range(n)]
    assign = {}
    pool = []
    for i in range(n):
        if holdout_person and persons[i] == holdout_person:
            assign[i] = "test"
        else:
            pool.append(i)
    for k in ("fall", "nonfall"):
        idx = [i for i in pool if kind[i] == k]
        rng.shuffle(idx)
        m = len(idx)
        if holdout_person:
            n_val = max(1, round(0.25 * m)) if m >= 2 else 0
            n_test = 0
        else:
            n_val = max(1, round(0.2 * m)) if m >= 3 else 0
            n_test = max(1, round(0.2 * m)) if m >= 3 else 0
        for j, i in enumerate(idx):
            assign[i] = "test" if j < n_test else "val" if j < n_test + n_val else "train"
    return assign


def metrics(y, pred):
    tp = int(((y == 1) & (pred == 1)).sum()); tn = int(((y == 0) & (pred == 0)).sum())
    fp = int(((y == 0) & (pred == 1)).sum()); fn = int(((y == 1) & (pred == 0)).sum())
    acc = (tp + tn) / max(1, len(y))
    prec = tp / (tp + fp) if tp + fp else 0.0
    rec = tp / (tp + fn) if tp + fn else 0.0
    f1 = 2 * prec * rec / (prec + rec) if prec + rec else 0.0
    return dict(tp=tp, tn=tn, fp=fp, fn=fn, accuracy=acc, precision=prec, recall=rec, f1=f1)


def to_cc(tflite_bytes, path):
    with open(path, "w") as f:
        f.write("// Generated from classifier_float32.tflite. Use with the TFLite Micro library.\n")
        f.write("#include <stdint.h>\n\nalignas(16) extern const unsigned char g_model_data[];\nextern const unsigned int g_model_data_len;\nalignas(16) const unsigned char g_model_data[] = {\n")
        for i in range(0, len(tflite_bytes), 12):
            f.write("  " + ", ".join(f"0x{b:02x}" for b in tflite_bytes[i:i + 12]) + ",\n")
        f.write(f"}};\nconst unsigned int g_model_data_len = {len(tflite_bytes)};\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data")
    ap.add_argument("out")
    ap.add_argument("--epochs", type=int, default=40)
    ap.add_argument("--batch", type=int, default=32)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--threshold", type=float, default=0.5)
    ap.add_argument("--holdout-person", default=None)
    a = ap.parse_args()

    os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")
    import tensorflow as tf
    random.seed(a.seed); np.random.seed(a.seed); tf.random.set_seed(a.seed)
    os.makedirs(a.out, exist_ok=True)

    d = np.load(a.data, allow_pickle=False)
    X, y, fidx, start = d["X"], d["y"].astype(np.int32), d["file_idx"], d["start"]
    files, persons, acts = list(d["files"]), list(d["persons"]), list(d["activities"])
    assign = split_files(files, persons, acts, a.holdout_person, a.seed)
    part = np.array([assign.get(int(i), "train") for i in fidx])
    Xtr, ytr = X[part == "train"], y[part == "train"]
    Xva, yva = X[part == "val"], y[part == "val"]
    Xte, yte = X[part == "test"], y[part == "test"]
    print(f"windows: train {len(ytr)} (FALL {int(ytr.sum())}), val {len(yva)} (FALL {int(yva.sum())}), test {len(yte)} (FALL {int(yte.sum())})")
    if len(yte) == 0 or yte.sum() == 0 or ytr.sum() == 0:
        raise SystemExit("A split has no FALL windows. Record more falls or check labels.")

    model = tf.keras.Sequential([
        tf.keras.layers.Input(shape=(ff.NFEAT,)),
        tf.keras.layers.Dense(16, activation="relu"),
        tf.keras.layers.Dense(16, activation="relu"),
        tf.keras.layers.Dense(1, activation="sigmoid"),
    ])
    model.compile(optimizer=tf.keras.optimizers.Adam(1e-3), loss="binary_crossentropy", metrics=["accuracy"])
    n1, n0 = int(ytr.sum()), int((ytr == 0).sum())
    cw = {0: 1.0, 1: min(20.0, n0 / max(1, n1))}   # falls are rare: weight them up
    cbs = [tf.keras.callbacks.EarlyStopping(monitor="val_loss", patience=8, restore_best_weights=True)] if len(yva) else []
    hist = model.fit(Xtr, ytr, epochs=a.epochs, batch_size=a.batch, validation_data=(Xva, yva) if len(yva) else None,
                     class_weight=cw, callbacks=cbs, verbose=0)
    history = {k: [float(x) for x in v] for k, v in hist.history.items()}
    print(f"trained {len(history['loss'])} epochs, params {model.count_params()}")

    # ---- evaluation on the test recordings only ----
    prob = model.predict(Xte, verbose=0).reshape(-1)
    pred = (prob >= a.threshold).astype(np.int32)
    m = metrics(yte, pred)
    print(f"TEST  confusion [[TN {m['tn']}, FP {m['fp']}], [FN {m['fn']}, TP {m['tp']}]]")
    print(f"      accuracy {m['accuracy']:.3f}  precision {m['precision']:.3f}  RECALL {m['recall']:.3f}  F1 {m['f1']:.3f}")

    sweep = []
    for th in [0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9]:
        mm = metrics(yte, (prob >= th).astype(np.int32))
        sweep.append(dict(threshold=th, recall=mm["recall"], precision=mm["precision"], fp=mm["fp"], fn=mm["fn"]))

    tfidx, tstart = fidx[part == "test"], start[part == "test"]
    hours = max(1e-9, int((yte == 0).sum()) / 3600.0)   # one window per second of recording
    fp_per_hour = m["fp"] / hours
    by_act = {}
    for code in sorted(set(acts[i] for i in set(tfidx.tolist()))):
        sel = np.array([acts[i] == code for i in tfidx])
        if code.startswith(FALL_PREFIX):
            pos = sel & (yte == 1)
            by_act[code] = dict(kind="fall", windows=int(pos.sum()), detected=int((pred[pos] == 1).sum()))
        else:
            by_act[code] = dict(kind="not_fall", windows=int(sel.sum()), false_alarms=int((pred[sel] == 1).sum()))
    # recording-level view: was each test fall recording caught at least once; did each non-fall recording stay quiet
    ev = {"falls_caught": 0, "falls_total": 0, "quiet_total": 0, "false_alarm_recordings": 0}
    for i in sorted(set(tfidx.tolist())):
        sel = tfidx == i
        if acts[i].startswith(FALL_PREFIX):
            ev["falls_total"] += 1
            ev["falls_caught"] += int((pred[sel & (yte == 1)] == 1).any())
        else:
            ev["quiet_total"] += 1
            ev["false_alarm_recordings"] += int((pred[sel] == 1).any())
    print(f"      recordings: falls caught {ev['falls_caught']}/{ev['falls_total']}, "
          f"non-fall recordings with a false alarm {ev['false_alarm_recordings']}/{ev['quiet_total']}, false-alarm windows/hour {fp_per_hour:.1f}")
    for code, v in by_act.items():
        if v["kind"] == "fall":
            print(f"      {code:14s} detected {v['detected']}/{v['windows']} fall windows")
        elif v["false_alarms"]:
            print(f"      {code:14s} FALSE ALARM in {v['false_alarms']}/{v['windows']} windows")

    # ---- export ----
    conv = tf.lite.TFLiteConverter.from_keras_model(model)
    tfl = conv.convert()
    with open(os.path.join(a.out, "classifier_float32.tflite"), "wb") as f:
        f.write(tfl)
    to_cc(tfl, os.path.join(a.out, "model_data.cc"))
    interp = tf.lite.Interpreter(model_content=tfl)
    interp.allocate_tensors()
    inp, outp = interp.get_input_details()[0], interp.get_output_details()[0]
    tprob = []
    for row in Xte:
        interp.set_tensor(inp["index"], row.reshape(1, -1).astype(np.float32))
        interp.invoke()
        tprob.append(float(interp.get_tensor(outp["index"])[0][0]))
    tprob = np.array(tprob)
    tdiff = float(np.abs(tprob - prob).max())
    print(f"      TFLite vs Keras max difference {tdiff:.2e}, model {len(tfl)} bytes")

    with open(os.path.join(a.out, "desktop_predictions.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["file", "start_sample", "y_true", "prob_tflite", "pred"])
        for k in range(len(yte)):
            w.writerow([files[int(tfidx[k])], int(tstart[k]), int(yte[k]), f"{tprob[k]:.6f}", int(tprob[k] >= a.threshold)])
    json.dump(history, open(os.path.join(a.out, "history.json"), "w"))
    report = dict(
        python=platform.python_version(), tensorflow=tf.__version__, seed=a.seed, epochs_run=len(history["loss"]), batch=a.batch,
        architecture=f"{ff.NFEAT}-16-16-1 (ReLU, ReLU, sigmoid)", parameters=int(model.count_params()), threshold=a.threshold,
        features=ff.FEATURE_NAMES, window_samples=ff.WIN, stride_samples=ff.STRIDE, sample_rate_hz=ff.FS,
        split="holdout person " + a.holdout_person if a.holdout_person else "by recording 60/20/20",
        windows=dict(train=int(len(ytr)), val=int(len(yva)), test=int(len(yte))),
        test_files=sorted(files[i] for i in set(tfidx.tolist())), class_weight=cw,
        test_metrics=m, threshold_sweep=sweep, per_activity=by_act, recording_level=ev,
        false_alarm_windows_per_hour=fp_per_hour, tflite_vs_keras_max_diff=tdiff, tflite_bytes=len(tfl),
    )
    json.dump(report, open(os.path.join(a.out, "training_report.json"), "w"), indent=1)

    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        cm = np.array([[m["tn"], m["fp"]], [m["fn"], m["tp"]]])
        fig, ax = plt.subplots(figsize=(3.6, 3.2))
        ax.imshow(cm, cmap="Blues")
        for (i, j), v in np.ndenumerate(cm):
            ax.text(j, i, str(v), ha="center", va="center", fontsize=14, color="white" if v > cm.max() / 2 else "black")
        ax.set_xticks([0, 1], ["NOT FALL", "FALL"]); ax.set_yticks([0, 1], ["NOT FALL", "FALL"])
        ax.set_xlabel("predicted"); ax.set_ylabel("actual"); ax.set_title("Test windows")
        fig.tight_layout(); fig.savefig(os.path.join(a.out, "confusion_matrix.png"), dpi=150)
    except Exception as e:  # noqa
        print("plot skipped:", e)
    print("wrote", a.out)


if __name__ == "__main__":
    main()
