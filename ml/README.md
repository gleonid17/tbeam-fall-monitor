# fall_ml: dataset, training and export

Runs on your laptop (or Colab). Input: recordings from `fall_logger` plus `labels.csv`. Output: a trained 13-16-16-1 network as `.tflite` and `model_data.cc`.

## Setup
```
python -m venv .venv && source .venv/bin/activate      # Windows: .venv\Scripts\activate
pip install numpy tensorflow scikit-learn matplotlib
```

## Steps
1. Pull recordings with the logger tool (`fall_logger/tools/fl_tool.py pull`). That gives `data/raw/*.bin` and `data/labels.csv`.
2. Fill in `activity` (and `person`, `quality`) in `labels.csv`. Use the codes from the checklist. Mark bad recordings `BAD`.
3. Build the windows:
   ```
   python build_dataset.py data/raw data/labels.csv data/windows.npz
   ```
   Read the warnings. A fall recording with "no clear impact" must be checked or marked BAD.
   Add `--exclude-sim` to leave out throws and bike tip-overs for a body-worn-only variant.
4. Train and evaluate:
   ```
   python train.py data/windows.npz out/
   python train.py data/windows.npz out_person/ --holdout-person Ro     # optional: unseen-person test
   ```
5. Copy `out/model_data.cc` to `fall_monitor/src/model_data.cc` and build `pio run -e fall_monitor_nn`.

## What is in `out/`
`training_report.json` (numbers for the report), `confusion_matrix.png`, `desktop_predictions.csv`, `history.json`, `classifier_float32.tflite`, `model_data.cc`.

## Method (for the report)
- 100 Hz IMU, 4 s windows, 1 s stride. 13 hand-made features (see `fall_features.py`), fixed scales so Python and C++ agree.
- Window labelled FALL if the impact is 0.5-3.0 s from its start. Ambiguous windows are dropped.
- Split by recording (never by window), so neighbouring windows cannot leak between train and test.
- Metrics on test recordings only: confusion matrix, accuracy, precision, recall, F1. Recall for FALL is the main one.
- Follows the course ML lab: dense network trained on a computer, float32 `.tflite`, converted to C++ bytes (`g_model_data`), run on the board with TFLite Micro. Differences: 13 inputs instead of 2, and real sensor data instead of x1+x2>1.
- `fall_features.py` and `firmware_features/fall_features.h` are twins. `tools/parity_test.py` checks that they match (max difference about 5e-7 on the test data).

## Known limits (write these in the report)
- Mattress falls are softer than real falls. Throws and bike tip-overs are simulated and board-only. Bike fall detection is not validated on a real rider.
- Three people only. Say so.
- Results on `tools/make_synthetic.py` data are meaningless. It only proves the code runs.
