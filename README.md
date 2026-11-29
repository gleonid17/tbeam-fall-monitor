# Fall detection and outdoor safety monitor (EPL428, University of Cyprus)

An individual project for EPL428 Internet of Things. A LilyGO T-Beam S3 Supreme worn on the body detects falls with a small neural network trained on its own IMU data, and adds the safety features of an outdoor monitor: a fall confirmation countdown, a stationary timer, off-route detection, an overdue check, alerts for a phone, and a Wi-Fi web page for setup.

| Folder | What |
|---|---|
| `firmware/logger/` | Data logger: records 100 Hz IMU runs to flash, dumped over USB |
| `ml/` | Feature code, dataset builder, training, cross-validation, export to TFLite Micro |
| `firmware/monitor/` | The monitor firmware, web page, route tools, and PC unit tests |

The specification (SRS) and the data-collection checklist are kept outside this repository.

## The fall classifier
- Input: 4 s windows (400 samples at 100 Hz), 1 s stride, 13 IMU features (acceleration and gyro statistics, free-fall time, jerk, post-impact stillness, pitch, roll, tilt change).
- Network: 13-16-16-1 with a sigmoid output, 513 parameters. The float32 `.tflite` is 4,120 bytes. It runs on the board with TFLite Micro.
- Data: recordings from three people; falls on a mattress, simulated throws and bike tip-overs, plus normal hiking and biking activities. Split by recording, never by window.
- Alert threshold: 0.6, chosen by cross-validation.

### Results (grouped 5-fold cross-validation by recording, 3 repeats)
| Threshold | Falls caught | False flags per hour (hiking and biking) | Window accuracy (hiking and biking) | Recall (all windows) | Precision (all windows) |
|---|---|---|---|---|---|
| 0.6 (used) | 90.6% | 49 | 94.7% | 80.5% | 43.7% |
| 0.5 | 92.5% | 69 | 93.7% | 85.0% | 39.1% |

Read these with the limits in mind:
- The final model is trained on all recordings and has no untouched test set. The figures above are the cross-validation estimate.
- The threshold was chosen on the same cross-validation that is reported, so the figures are slightly optimistic.
- The amount of ordinary walking and biking data is small (about 2 minutes of walking and 72 seconds of straight biking), so the real false-flag rate in ordinary use is not measured.
- Falls are simulated, from three people, with the board in a pouch. Bike tip-overs are the weakest case (13 of 18 caught).

Details: `ml/README.md`, `ml/cv_results.txt`.

## Fall confirmation, so a false flag does not message anyone
A flag from the network is not an alert. After a flag the board waits for 5 s of stillness, then starts a 30 s countdown on the display. The user cancels with the BOOT button or the web page button, or the board drops the flag itself if GPS shows the user moving on at 1 m/s or more for 5 s (and, when a route is loaded, staying on it). Only an uncancelled countdown creates an alert, and the phone sends the SMS. Stops, crossings and a stumble followed by standing up can still reach the countdown, so zero false flags is not claimed.

## Status
| Part | State |
|---|---|
| Decision logic (`firmware/monitor/src/core/`) | Unit-tested on a PC, 76 checks (`firmware/monitor/tests/run_tests.sh`) |
| Features in C++ against the Python training code | Compared on real windows, maximum difference about 5e-7 |
| Firmware with the trained network | Built with PlatformIO and run on the board earlier (probabilities vary with movement, web page reachable from a phone) |
| Fall countdown and cancel, route tracking and map, off-route alert, stationary and overdue, SMS through Tasker | Written; being tested on the board outdoors. Not verified yet |
| Route building for Cyprus, upload, route search, Navigate button, heading arrow | Written; see `firmware/monitor/README.md` |
| Phone alerts | Tasker on the Pixel 7 polls the board's `/alert` and sends the SMS; there is no separate app |

See `firmware/monitor/README.md` for the list of what is missing.

## Build
Each firmware folder is a PlatformIO project. For the monitor use the trained-network environment:
```
cd firmware/monitor
pio run -e fall_monitor_nn -t upload
```
Training and cross-validation are described in `ml/README.md`. Phone alerts: `firmware/monitor/TASKER.md`.
