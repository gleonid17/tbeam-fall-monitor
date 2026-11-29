# fall_monitor: full system firmware (PlatformIO, T-Beam S3 Supreme)

Fall detection, stationary timer with grace and break, off-route detection, overdue check, alert queue, board-hosted Wi-Fi and a single simple web page.

## Build and flash
```
pio run -t upload
pio device monitor
```
First boot prints the GPS model and the PSRAM and flash size. Join Wi-Fi `FallMonitor` / `fall12345`, open `http://192.168.4.1/`.

## Status: read this first
| Part | State |
|---|---|
| Core logic in `src/core/` (alerts, route, trips, fall detector, safety) | Tested on a PC: `tests/run_tests.sh`, 76 checks, 0 failed |
| Feature code vs the Python training code | Verified identical (parity test in `fall_ml`) |
| `src/main.cpp` (IMU, GPS, web server, OLED, storage glue) and `src/web_page.h` | Written, **never compiled or run on the board** |
| Classifier, default build | **Placeholder rule** in `src/core/classifier.h`, so everything else can be tested now |
| On-board TFLite Micro inference (`src/nn_tflm.cpp`) | Written like the course ML lab, **never compiled**. `src/model_data.cc` currently holds a model trained on FAKE data, only to prove the path |

Expect a few compile errors on the first build. Send them to me and they get fixed quickly.

## Switching to the trained network
1. Train in `fall_ml` and copy `out/model_data.cc` over `src/model_data.cc` (same symbols as the lab).
2. `pio run -e fall_monitor_nn -t upload`. The serial monitor prints `nn: ready, model ... bytes`.
3. Platform and library versions match the lab (espressif32 6.9.0, TensorFlowLite_ESP32 1.0.0). If the MicroInterpreter lines fail to compile, copy those lines from the lab's `src/common/model_runner.cpp` into `src/nn_tflm.cpp`.
The presentation must use this build, not the placeholder.

## Using it
- Web page: status, start/stop trip, upload a route (`tools/make_route.py route.gpx -o route.rte`), stationary and overdue cards, break button.
- "Demo timers" shortens the timers to seconds for the presentation. "Field timers" restores the real ones.
- Settings can also be changed at `/config?still=..&grace=..&fallstill=..&offroute=..&answer=..&cooldown=..&corridor=..&thr=..&ap=..`.
- Alerts for the phone: see `TASKER.md`.

## Files on the board
`/trips.csv` (finished trips), `/trip_active.txt` (an unfinished trip is closed at next boot), `/r/<id>.rte` (routes).
