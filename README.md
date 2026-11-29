# Fall detection and outdoor safety monitor (EPL428, University of Cyprus)

LilyGO T-Beam S3 Supreme. A small neural network (13 features, 16-16-1) decides fall / not fall from IMU data;
the board adds stationary timer, off-route detection, overdue check and alerts, and hosts a simple web page.

| Folder | What |
|---|---|
| `docs/` | Spec (SRS v0.5), data-collection checklist |
| `firmware/logger/` | Data logger: records 100 Hz IMU runs to flash, dumped over USB |
| `ml/` | Feature code, dataset builder, training, export (course ML lab pipeline) |
| `firmware/monitor/` | Full system firmware, web page, TFLite Micro inference (`fall_monitor_nn` env) |

Build: `pio run` inside a firmware folder. Training: see `ml/README.md`. Phone alerts: `firmware/monitor/TASKER.md`.

## Status
See the README in each folder. Hardware testing and results are added as they are done (see commit history).
