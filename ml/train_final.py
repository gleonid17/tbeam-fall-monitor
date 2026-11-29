#!/usr/bin/env python3
"""Train the DEPLOYMENT model on all recordings (no test split) with the settings chosen by cross-validation.

  python train_final.py data/windows.npz out_final/ [--threshold 0.6]

Same network and recipe as train.py (13-16-16-1, Adam 1e-3, batch 32, up to 40 epochs, early stopping on a
validation set of 20% of the recordings, FALL class weight n0/n1 capped at 20). Because every recording is used
for training or validation, the numbers in desktop_predictions.csv are NOT test results: use cv_analyse.py
(cross-validation) for the honest performance estimate.
Outputs: classifier_float32.tflite, model_data.cc, training_report.json, history.json, desktop_predictions.csv
"""
import argparse, csv, json, os, platform, random
import numpy as np
import fall_features as ff
from train import to_cc, FALL_PREFIX

ap = argparse.ArgumentParser()
ap.add_argument("data"); ap.add_argument("out")
ap.add_argument("--threshold", type=float, default=0.6)
ap.add_argument("--seed", type=int, default=0)
a = ap.parse_args()
os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")
import tensorflow as tf
random.seed(a.seed); np.random.seed(a.seed); tf.keras.utils.set_random_seed(a.seed)
os.makedirs(a.out, exist_ok=True)

d = np.load(a.data, allow_pickle=False)
X, y, fidx, start = d["X"], d["y"].astype(np.int32), d["file_idx"], d["start"]
files, acts = list(d["files"]), list(d["activities"])
rng = random.Random(a.seed)
split = {}
for kind in (True, False):
    idx = [i for i in range(len(files)) if acts[i].startswith(FALL_PREFIX) == kind]
    rng.shuffle(idx)
    nv = max(1, round(0.2 * len(idx)))
    for j, i in enumerate(idx):
        split[i] = "val" if j < nv else "train"
part = np.array([split[int(i)] for i in fidx])
tr, va = part == "train", part == "val"
print(f"windows: train {int(tr.sum())} (FALL {int(y[tr].sum())}), val {int(va.sum())} (FALL {int(y[va].sum())})")

model = tf.keras.Sequential([tf.keras.layers.Input(shape=(ff.NFEAT,)),
                             tf.keras.layers.Dense(16, activation="relu"),
                             tf.keras.layers.Dense(16, activation="relu"),
                             tf.keras.layers.Dense(1, activation="sigmoid")])
model.compile(optimizer=tf.keras.optimizers.Adam(1e-3), loss="binary_crossentropy", metrics=["accuracy"])
n1, n0 = int(y[tr].sum()), int((y[tr] == 0).sum())
cw = {0: 1.0, 1: min(20.0, n0 / max(1, n1))}
hist = model.fit(X[tr], y[tr], epochs=40, batch_size=32, validation_data=(X[va], y[va]), class_weight=cw, verbose=0,
                 callbacks=[tf.keras.callbacks.EarlyStopping(monitor="val_loss", patience=8, restore_best_weights=True)])
history = {k: [float(x) for x in v] for k, v in hist.history.items()}
print(f"trained {len(history['loss'])} epochs, params {model.count_params()}")

tfl = tf.lite.TFLiteConverter.from_keras_model(model).convert()
open(os.path.join(a.out, "classifier_float32.tflite"), "wb").write(tfl)
to_cc(tfl, os.path.join(a.out, "model_data.cc"))
interp = tf.lite.Interpreter(model_content=tfl); interp.allocate_tensors()
inp, outp = interp.get_input_details()[0], interp.get_output_details()[0]
prob = []
for row in X:
    interp.set_tensor(inp["index"], row.reshape(1, -1).astype(np.float32)); interp.invoke()
    prob.append(float(interp.get_tensor(outp["index"])[0][0]))
prob = np.array(prob)
kp = model.predict(X, verbose=0).reshape(-1)
diff = float(np.abs(prob - kp).max())
print(f"TFLite vs Keras max difference {diff:.2e}, model {len(tfl)} bytes")

with open(os.path.join(a.out, "desktop_predictions.csv"), "w", newline="") as f:
    w = csv.writer(f); w.writerow(["file", "start_sample", "y_true", "prob_tflite", "pred", "split"])
    for k in range(len(y)):
        w.writerow([files[int(fidx[k])], int(start[k]), int(y[k]), f"{prob[k]:.6f}", int(prob[k] >= a.threshold), part[k]])
json.dump(history, open(os.path.join(a.out, "history.json"), "w"))
json.dump(dict(python=platform.python_version(), tensorflow=tf.__version__, seed=a.seed, epochs_run=len(history["loss"]),
               architecture=f"{ff.NFEAT}-16-16-1 (ReLU, ReLU, sigmoid)", parameters=int(model.count_params()),
               threshold=a.threshold, threshold_note="chosen by 5-fold cross-validation by recording (see cv_results.txt)",
               features=ff.FEATURE_NAMES, window_samples=ff.WIN, stride_samples=ff.STRIDE, sample_rate_hz=ff.FS,
               windows=dict(train=int(tr.sum()), val=int(va.sum())), class_weight=cw,
               note="trained on all recordings; desktop_predictions.csv is not a test result",
               tflite_vs_keras_max_diff=diff, tflite_bytes=len(tfl)), open(os.path.join(a.out, "training_report.json"), "w"), indent=1)
print("wrote", a.out)
