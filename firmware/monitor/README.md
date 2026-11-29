# Monitor firmware (LilyGO T-Beam S3 Supreme)

Fall detection with a neural network on the board, fall confirmation, stationary timer with grace period and break, route tracking and off-route detection, overdue check, an alert queue for the phone, a Wi-Fi access point and a web page.

The decision logic is in `src/core/` and is tested on a PC. `src/main.cpp` is the hardware glue (IMU, GPS, display, web server, flash files).

## Build and flash
The default PlatformIO environment is a placeholder rule without the network. Always use `fall_monitor_nn`:
```
pio run -e fall_monitor_nn -t upload
pio device monitor
```
On Windows the scripts do the same and write a log: `build_monitor.bat` (build, errors and SUCCESS shown), `upload_monitor.bat` (build and upload), `capture_serial.bat` (60 s of serial output; press RESET after it starts). Close any serial monitor before uploading.

`src/model_data.cc` is the final trained model from `ml/out_final/`. Platform and library versions match the course ML lab: espressif32 6.9.0 and TensorFlowLite_ESP32 1.0.0. The network runs through `src/nn_tflm.cpp`. If the network fails to start, the board prints `nn: init failed` and falls back to the placeholder rule in `src/core/classifier.h`.

## Connect
The board starts a WPA2 Wi-Fi network: `FallMonitor`, password `fall12345`. Open `http://192.168.4.1/`. Until a phone has connected once, the OLED shows the first-use instructions. The page works on Android and iPhone.

## Web page
- **Status:** state, GPS fix, speed, heading, the classifier output, the last fall flag, trip time against the estimate, route progress and distance from the route line, and the last alert.
- **Trip:** pick a route and Hiking or Bike, then Start. The route list has a search box that filters by name or number (accents ignored). Any route can be started in either mode; the mode only changes the duration estimate for the overdue check.
- **Navigate to start:** with a route selected, a button opens Google Maps to the first point of the route (Drive, Walk, Bike or Transit) and turns the board's Wi-Fi off for 45 minutes so the phone can use its own connection. BOOT brings the Wi-Fi back. An alert or a fall countdown also switches it on. Do not use this once a trip has started, because the phone cannot receive alerts while the Wi-Fi is off.
- **Map:** the route as a blue line and your position as a red arrow (north-up). The arrow points the way you are moving, from GPS course; it shows only once you have moved at 1 m/s or more, and keeps the last direction when you stop. Before that it is a dot. The map is drawn only while a trip with a route is active.
- **Cards that appear when needed:** stationary prompt with break buttons, break, overdue prompt, fall countdown with a cancel button.
- **Setup:** upload a `.rte` route file, Demo timers and Field timers, Wi-Fi off, Reset (clears the first-connection flag; refused during a trip).

## OLED
First-use instructions, `NO ROUTE` or `READY`, `MONITORING` with the GPS state, the route map with a heading triangle (monitoring, with a route and a fix), `STATIONARY` with the grace time, `OVERDUE`, `FALL? / PRESS BOOT TO CANCEL / alert in N s`, `FALL / ALERT SENT`, and `Reset done`. The bottom line shows the last probability, the alert count and `wifi-off` when the Wi-Fi is off.

## Fall confirmation
1. The network gives a probability of at least `prob_threshold` (0.6).
2. The existing fall detector waits for `fall_still_s` (5 s) of stillness.
3. A countdown of `fall_countdown_s` (30 s) starts, with the OLED prompt.
4. It is cancelled by BOOT, by `POST /fall/cancel`, or dropped if GPS speed is at least `fall_move_mps` (1.0 m/s) for `fall_move_s` (5 s) while within the corridor of the route (or with no route loaded).
5. Otherwise an alert is queued. The phone reads it from `/alert?fmt=txt` and sends the SMS (`TASKER.md`).

## Routes
A route file (`.rte`) holds integer latitude and longitude (microdegrees) and elevation in metres, about 10 bytes per point, with a CRC32. The board stores uploaded routes as `/r/<id>.rte`, using the id inside the file.

Run these on a PC, from `firmware/monitor/`, with Python 3 and internet access (standard library only):

```
python tools/fetch_cyprus.py --popular --dataset openmeteo --max-points 800
```
Builds a set of well-known Cyprus trails from OpenStreetMap (geometry through Overpass, elevation from Open-Meteo or Open Topo Data) into `routes/001.rte` and up, with `routes/index.csv` listing number, name and length. Without `--popular` it searches every hiking and cycling route in Cyprus (`--kinds`, `--max-routes`, `--min-km`, `--max-km`, `--max-gap-m`). Routes whose ways do not join within 300 m, and routes outside 2 to 80 km, are skipped and printed. Open-Meteo has an hourly request limit; when it blocks, the rest of the run uses Open Topo Data, which is slower (1000 requests a day). Elevation is cached in `routes/elevation_cache.json` (not committed), and a rerun continues where it stopped.

```
python tools/fetch_route.py --relation <osm id> --out routes/018.rte --id 18 --name "Name"
python tools/fetch_route.py --list --bbox 34.95,33.30,35.10,33.45 --kind hiking
python tools/make_route.py trail.gpx routes/019.rte --id 19 --name "Name"
```
One route from OpenStreetMap (`--largest-piece` keeps only the longest connected piece when the ways have gaps), a list of routes in an area, or a route from a GPX or CSV file.

```
python tools/upload_routes.py routes
```
Join the board's Wi-Fi first, then this sends every `.rte` file in the folder. The page's upload box does the same for one file. Joining the board's Wi-Fi cuts the PC's internet, so build the routes first. Ids must be unique, and uploading an id again replaces that route.

A route built from an OpenStreetMap relation can have gaps between its ways. A gap that is bridged by a straight line makes the distance-from-route figure wrong along that stretch.

## Settings
Defaults are in `src/core/config.h`. They can be changed at run time with `/config`, for example `/config?fallcd=10` shortens the countdown for a test. Parameters: `still`, `grace`, `fallstill`, `offroute`, `answer`, `cooldown`, `corridor`, `fallcd`, `thr`, and `ap` (`field` to use the Wi-Fi rules). The Demo timers button sets short timers for a presentation.

| Setting | Default | Meaning |
|---|---|---|
| `prob_threshold` | 0.6 | classifier threshold |
| `fall_still_s` | 5 | stillness after a fall-like window |
| `fall_countdown_s` | 30 | time to cancel before the alert |
| `fall_move_mps`, `fall_move_s` | 1.0, 5 | movement that drops a fall flag |
| `still_after_s` | 120 | not moving this long gives the stationary prompt |
| `grace_s` | 30 | time to start a break |
| `break_max_s` | 1800 | longest break |
| `offroute_s`, `corridor_m` | 30, 40 | seconds outside the corridor before the off-route alert, and the corridor width |
| `overdue_answer_s` | 300 | answer window for the overdue prompt |
| `ap_always_on` | true | demo: Wi-Fi always on so the phone can poll `/alert` |

## HTTP interface
| Path | Purpose |
|---|---|
| `GET /` | the page |
| `GET /status` | state, GPS, heading, route progress, alerts, countdowns, and the list of routes |
| `GET /alert[?fmt=txt]` | the next unsent alert (JSON, or one text line for Tasker); each alert is returned once |
| `GET /route/points?id=N` | route points for the map (about 200) |
| `POST /route/upload` | upload a `.rte` file (multipart field `f`, at most 120 KB, CRC checked) |
| `POST /route/start?id=N&mode=hike\|bike` | start a trip (id 0: monitor only) |
| `POST /route/stop` | end the trip |
| `POST /break?minutes=N`, `POST /break/end` | start and end a break |
| `POST /overdue/answer?ok=1` or `?help=1` | answer the overdue prompt |
| `POST /fall/cancel` | cancel a fall countdown (same as BOOT) |
| `POST /ap/travel?min=N` | Wi-Fi off for N minutes (5 to 180) |
| `POST /ap/off` | Wi-Fi off by the field rules (refused while `ap_always_on` is true) |
| `POST /reset` | clear the first-connection flag; refused during a trip |
| `/config?...` | change settings (above) |

## Files on the board
`/r/<id>.rte` routes, `/trips.csv` finished trips (used to fit the duration estimate after 3 trips), `/trip_active.txt` the checkpoint of an unfinished trip, saved every minute. The next boot closes an unfinished trip at its last checkpoint. The first-connection flag is stored in flash preferences.

## Tests
```
sh tests/run_tests.sh
```
Builds and runs the hardware-free unit tests (needs g++ and python3): classifier, fall detector, alerts, stationary and break logic, off-route, overdue, trip store and Wi-Fi rules, route loading and matching, trip history. 76 checks.

## Status and known gaps
Tested on a PC: the decision logic. Run on the board earlier with the trained network: classification, the web page from a phone. Written but still to be verified on the board outdoors: GPS fix, route tracking and maps, off-route alert, fall countdown with BOOT and page cancel, stationary and break, overdue check, the Tasker SMS path, the Navigate button and Wi-Fi-off mode, first-boot and reset.

Not implemented:
- Logging of window features, predictions and timing to flash (`invoke_us`, `age_us`). Only a few messages go to the serial port.
- A separate loading screen while a route is read and the GPS fix is checked; the OLED shows the GPS state instead.
- `GET /routes`; the route list is part of `/status`.
- The Wi-Fi rules of the field mode (off while moving) have not been exercised; the demo keeps the Wi-Fi on.
- The Pixel 7 app over Bluetooth; the demo uses Tasker polling `/alert`.
- Compass heading; the arrow uses GPS course only.
