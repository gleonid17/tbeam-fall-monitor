# Software Requirements Specification: EPL428 Machine Learning Lab and Outdoor Safety Monitor on LilyGO T-Beam S3 Supreme

**Course:** EPL428 Internet of Things, University of Cyprus
**Student:** George (individual project)
**Version:** 0.5 (20 Nov 2026). Replaces v0.4. Open questions removed and answered. Adds the course machine learning lab, which changes the classifier to a neural network.
**Presentation:** Thursday 3 Dec 2026, 5 to 10 minutes (plan for 5). Exact time to be confirmed.
**Report and GitHub repository:** due 29 Nov 2026 (tentative)

**Status key:** **[CONFIRMED]** required by the course or the professor's lab material. **[ANSWERED]** answered by George. **[DECIDED]** our design choice. **[TEST]** an assumption to check on the hardware.

---

## 1. Introduction

### 1.1 Purpose
Define what the project delivers, how it's built and tested, and the order to build it.

### 1.2 Two linked parts
1. **Reference pipeline [DECIDED]:** the course ML lab shows how to train a small neural network on a computer and run it on the T-Beam S3 Supreme with TensorFlow Lite Micro. The lab is not a submission for George. Its steps (Section 4A) are the model for the project's classifier.
2. **Outdoor safety monitor [DECIDED]:** a device carried by a hiker or cyclist. It classifies movement as fall or not fall using the model from part 1, tracks position against a preloaded route, and raises alerts for a fall, a long stop, leaving the route, or being overdue.

The fall classifier is a machine learning model. It follows the same pipeline as the course lab.

### 1.3 Definitions
| Term | Meaning |
|---|---|
| IMU | Six-axis accelerometer and gyroscope (QMI8658) |
| Window | A block of consecutive sensor readings used as one model input |
| TFLite Micro | TensorFlow Lite for microcontrollers. Runs the trained model on the board |
| Route file | A compact file on board flash with a route's coordinates, elevation and bounding box |
| Corridor | The allowed distance from the route line before an off-route alert |
| Access point (AP) | The board's own Wi-Fi network, which the phone joins to use the web page |
| Grace period | Time after a stationary event for the user to start a break before an alert |
| Recall | Share of actual falls the model detects. The primary metric |

### 1.4 References
- Course lab: *Machine learning on the LilyGo T Beam S3 Supreme* (EPL428 student laboratory), with its Colab workflow, firmware and analysis tools
- LilyGO T-Beam S3 Supreme specification: ESP32-S3, Wi-Fi and Bluetooth 5.0, SX1262 LoRa, GPS (MAX-M10S or L76K), QMI8658 IMU, BME280, QMC6310 magnetometer, SH1106 OLED 128×64, 18650 holder, BOOT button
- OpenStreetMap Overpass API (routes tagged `route=hiking` or `route=bicycle`)
- Open Topo Data public API (EU-DEM 25 m, stated vertical accuracy ±7 m RMSE, max 100 locations per request)

---

## 2. Decisions

| # | Decision | Status | Reason |
|---|---|---|---|
| D1 | Individual project | [CONFIRMED] | Professor |
| D2 | Core deliverable is fall classification, not forecasting | [CONFIRMED] | Professor |
| D3 | Classification runs on the board | [CONFIRMED] | Professor |
| D4 | The course ML lab is not a submission for George. It is the reference pipeline for the project's classifier | [ANSWERED] | George |
| D5 | The classifier is a neural network, trained on a computer and run on the board with TFLite Micro, following the lab pipeline | [DECIDED] | Follows the course lab pipeline; meets the project's ML requirement |
| D6 | Training happens on Google Colab or local Python 3.11. Inference happens on the board. No training on the board | [CONFIRMED] | Lab section 1 and 5 |
| D7 | Routes are uploaded from the phone over the board's Wi-Fi page, not USB | [DECIDED] | USB is inconvenient in the field |
| D8 | No internet on the board in the field; no SIM. The demo needs no internet on the board (D11) | [DECIDED] | No SIM, no reliable coverage on trails |
| D9 | The board hosts its own Wi-Fi access point and web page for control | [DECIDED] | Works on any phone |
| D10 | Routes are preloaded before the trip; APIs are used at home only | [DECIDED] | No signal on the trail |
| D11 | SMS is required. Demo: the phone joins the board's Wi-Fi, and Tasker polls the board's `/alert` endpoint and sends the SMS when an alert appears. Field design: the Pixel 7 app receives the alert over Bluetooth and sends the SMS | [DECIDED] | George requires SMS; Tasker avoids building the Android app and needs no internet on the board |
| D12 | Field power is a USB-C power bank, which George has | [ANSWERED] | George |
| D13 | All mode, route and break control comes from the web page; no button input | [DECIDED] | Web page covers all selection |
| D14 | Access point on at power-up until a route starts; on when stationary; on during a break; on for the overdue answer window; off while moving | [DECIDED] | Lets the user select, break and answer without buttons |
| D15 | Access point off when idle, to save battery | [DECIDED] | Power budget |
| D16 | Access point protected with WPA2 | [DECIDED] | Stops anyone nearby connecting |
| D17 | Every route is available for both hiking and bike; mode is chosen on the page | [DECIDED] | Simplifies the route file |
| D18 | Trip duration is estimated from past ended trips, once a minimum count is reached | [ANSWERED] | George: in scope |
| D19 | Overdue: loud prompt on the phone, 5-minute answer window on the page, then alert if unanswered | [ANSWERED] | George: in scope |
| D20 | Network stays on during a break, so the break can be ended from the page | [ANSWERED] | George |
| D21 | A trip ends when the board is switched off. Checkpoints are saved to flash; an unfinished trip closes at its last checkpoint on the next boot | [ANSWERED] | George |
| D22 | A first-connection flag controls the first-boot instructions | [ANSWERED] | George |
| D23 | Reset clears the flag, disconnects the phone and shows a switch-off message. Disabled during a trip | [ANSWERED] | George |
| D24 | The page is served over Wi-Fi, not Bluetooth | [DECIDED] | Works on Android and iPhone |
| D25 | Reset clears only the first-connection flag. Trip history and route files are kept | [DECIDED] | Not answered; default chosen. Change if a full wipe is wanted |
| D26 | Stationary detection is a timer rule combined with the model's output, not a separate class | [DECIDED] | Simpler; in scope per George |
| D27 | Tilt (pitch and roll) and rotation rate are model input features. Magnetometer heading is not used | [DECIDED] | Separates a bike lean from a fall when combined with impact and stillness |
| D28 | KIOS upload is not required | [ANSWERED] | George |
| D29 | A 5-page report and a GitHub repository are required | [ANSWERED] | George |
| D30 | The loud alarm sounds through the Pixel 7 (phone sound). No board buzzer | [ANSWERED] | George |
| D31 | Map on the OLED is north-up and centred on the user; rotation and zoom are optional | [DECIDED] | Feasible with stored data |
| D32 | Everything discussed is in scope, with the Thursday demonstration plan in Section 3.4 | [ANSWERED] | George; a demo can't show all of it |

---

## 3. Scope

### 3.1 Tier 1: must work for the course
- Fall classifier: neural network on the board, shown on the OLED
- Offline evaluation: confusion matrix, accuracy, precision, recall and F1, with recall for FALL as the primary metric

### 3.2 Tier 2: built if Tier 1 works
- Stationary timer, grace period and break mode
- SMS alert from the Pixel 7 app
- Route loading and off-route detection
- Board-hosted web page: route upload and selection, break, status, reset
- Map on the OLED and on the page
- Overdue check with trip history and duration estimate
- First-boot instructions and first-connection flag

### 3.3 Tier 3: described in the report as design or future work
- Multiple routes on one map
- Map rotation, zoom and panning
- Compass heading from the magnetometer
- KIOS upload (not required, D28)

### 3.4 Thursday demonstration (3 Dec)
Build and show, in this order:
1. The fall classifier running on the board, with the state shown on the OLED
2. The stationary timer and grace period
3. An SMS sent by the phone with Tasker, triggered by an alert from the board's `/alert` endpoint (D11)
4. The overdue alarm through the phone's sound, if time remains

Show as design, with a screenshot or diagram:
- The board-hosted page, break and reset controls, and first-boot instructions
- Route loading, the off-route corridor and the maps
- Trip history and the duration estimate

**Rule:** if an item isn't working by Wednesday 2 Dec evening, it becomes a design slide.

---

## 4. Hardware and Constraints

| Item | Detail | Impact |
|---|---|---|
| Processor | ESP32-S3, dual-core, 240 MHz | Model inference, features, display, web server |
| Flash | The course lab lists 8 MB; the quick-start guide lists 16 MB. [TEST] which applies | Route files, page and logs fit either way |
| Storage | No SD card | Use flash only |
| IMU | QMI8658 | Fall features |
| GPS | MAX-M10S or L76K | Position, speed, heading |
| Environmental | BME280 | Not used for the model |
| Display | SH1106 OLED, 128×64 | Status, prompts, map |
| Buttons | Reset and power only | Not used for control |
| Radio | Wi-Fi access point, Bluetooth 5.0, LoRa SX1262 | Page; phone link |
| Power | USB-C power bank | Field power |
| Phone | Google Pixel 7, Android | Bluetooth link, SMS app, alarm sound |

**Lab constraints (course material):**
- USB Serial is the observation method for the lab.
- Do not use GPIO 2 or GPIO 4 as general LEDs. GPIO 4 is assigned to the LoRa BUSY signal.
- Use the SX1262 board definition in `utilities.h` and the `t-beams3-supreme` board identifier.

---

## 4A. Reference Pipeline: Course ML Lab (Stages A to E)

**Goal:** train a neural network with 2 inputs, two hidden layers of 16 ReLU units, and 1 sigmoid output (337 parameters). Predict class 1 when the sigmoid output is at least 0.5. Compare sequential and two-core firmware.

| Stage | Task | Evidence to keep |
|---|---|---|
| A | Prepare and build the project | Successful build for the correct target |
| B | Train and export the classifier | Training report, model and predictions |
| C | Run the sequential version | At least 160 CSV rows with core IDs |
| D | Run the two-core version | At least 160 CSV rows with core IDs |
| E | Compare and explain | Measurements, answers and conclusions |

**Pipeline:**
1. Colab workflow: setup, training for 20 epochs in batches of 32, 640/160/200 split, export `classifier_float32.tflite`, `model_data.cc`, `training_report.json`, `desktop_predictions.csv`, `history.json`
2. Copy `model_data.cc` into `src/common/model_data.cc` (replace; do not add a second copy)
3. Build and upload `single_core`, then capture a log of at least 160 valid rows with `log2file`
4. Analyse with `tools/analyse_log.py`: it discards the first 16 rows and reports `rows`, `sequence_gaps` and core IDs
5. Build, upload and capture `dual_core` and `same_core_tasks` the same way
6. Compare sequential and two-core medians, means and maxima of `invoke_us` and `age_us`, using the same sample period

**Core settings:** `SAMPLE_PERIOD_MS=200`, `REPORT_DELAY_MS=0`. Repeat each run three times where possible.

**Submission:**
- `training_report.json`, `classifier_float32.tflite`, the active `model_data.cc`, `desktop_predictions.csv`
- Raw logs and the analysis summary, with screenshots showing mode and core IDs
- A completed comparison table and a short report
- Answers to the 12 questions in lab section 15
- A conclusion of about 150 words, using the measurements and their limits

**Status:** not a submission for George. It is followed as the model for the project's classifier (Section 6.6), and the steps below are the reference for that work.

---

## 5. Software Architecture

### 5.1 Preparation at home
1. Get route geometry from OpenStreetMap through Overpass: relations with `route=hiking` or `route=bicycle`, in the area of the route.
2. Get elevation from Open Topo Data, in batches of 100 points.
3. Build the route file: route ID, name, points as (latitude, longitude, elevation) in compact integers, and the bounding box. No mode field (D17).
4. Upload the route file from the phone over the board's Wi-Fi page, with a checksum and retry.
5. Train the classifier on the recorded sessions, export it, and convert it to C bytes (Section 6.6).

### 5.2 Route file format
- Latitude and longitude as 32-bit integers in microdegrees; elevation as 16-bit integer metres
- About 10 bytes per point. A 5,000-point route is about 50 KB

### 5.3 Board firmware modules
| Module | Responsibility |
|---|---|
| Sensor | Read IMU at about 50 Hz; GPS at about 1 Hz |
| Window | Sliding windows of readings |
| Features | Peak acceleration, free-fall duration, impact spike, variance, GPS speed, pitch, roll, rotation rate |
| Classifier | TFLite Micro model; fall probability per window |
| Stillness timer | Stationary event after N minutes |
| Route tracker | Match fix to route, track progress, distance to route |
| Break manager | Start and end breaks; enforce the maximum length |
| Access point | Turn Wi-Fi on and off by rule (Section 5.5) |
| Web server | Serve the page and handle requests |
| Alert manager | Cooldown, grace period, overdue window, queue |
| Trip history | Store ended trips and checkpoints; fit the duration estimate |
| Display | Waiting, loading, status, prompts and the OLED map |
| Logger | Window features and events to flash |

### 5.4 Phone application (Pixel 7; field design, not needed for the Thursday demo)
- A minimal Android app that connects to the board over Bluetooth Low Energy, receives alerts, and sends an SMS through the phone's SMS system
- Runs in the background as a foreground service, so it keeps listening with the screen off
- Plays the alarm sound for the overdue prompt

### 5.5 Board-hosted web page
- Served at the board's address (usually 192.168.4.1) over the board's WPA2-protected Wi-Fi network
- Stored in flash as compressed HTML, CSS and JavaScript
- Functions: upload route, select route and mode, start and stop route, start break with duration, end break, status with map, reset (when no trip is active), turn the access point off
- Polls status about once a second
- Works on Android and iPhone

### 5.6 Access point rules
| When | Access point |
|---|---|
| Power-up | On until a route is started; on the first boot, instructions are shown first (5.8) |
| Route moving | Off |
| Stationary event | On, with the break prompt |
| Break active | On, so the break can be ended |
| Overdue | On, for the 5-minute answer window |
| Idle with no phone | Off after a timeout [TEST] |
| Trip ended (power off) | Off, because power is removed |

### 5.7 Messages between page and board
| Method and path | Purpose |
|---|---|
| `GET /` | Serve the page |
| `GET /routes` | List routes |
| `POST /route/upload` | Upload a route file with checksum |
| `POST /route/start` with `{"id":3,"mode":"bike"}` | Start a route |
| `POST /route/stop` | Stop the route |
| `POST /break` with `{"minutes":10}` | Start a break |
| `POST /break/end` | End a break |
| `POST /overdue/answer` with `{"ok":true}` or `{"help":true}` | Answer the overdue prompt |
| `GET /status` | State, GPS fix, progress, active alert |
| `GET /alert` | Latest unsent alert as JSON, or empty. Polled by Tasker in the demo |
| `POST /reset` with `{"confirm":true}` | Clear the first-connection flag and disconnect. Refused during a trip |
| `POST /ap/off` | Turn the access point off |

### 5.8 First boot, trip end and reset
- **First-connection flag:** stored in flash; set when a phone first connects; survives power cycles.
- **First boot with flag false:** OLED shows the network name, password and the instruction to connect and turn on connect automatically. Shown until a phone connects.
- **Phone auto-join:** phones join saved networks in range. Test that the phone doesn't switch to mobile data when the network has no internet. [TEST]
- **Trip end:** the trip ends when the board is switched off. Checkpoints are saved to flash [TEST interval]. The next boot closes an unfinished trip at its last checkpoint.
- **Reset:** clears the first-connection flag, disconnects, shows "Reset done. Switch the device off." Disabled during a trip (D23, D25).

---

## 6. Detection Rules

### 6.1 Fall
- A fall shows as a short free-fall or impact, followed by stillness for N seconds [TEST N].
- The model receives the features in 5.3 for each window and outputs a fall probability. A window is a FALL when the probability is at least 0.5, as in the lab.
- Tilt: after a fall, the board often ends at a large pitch or roll and stays there [TEST].
- **Bike case:** a lean into a turn is not a free-fall and the rider keeps moving, so the model and stillness rule exclude it.

### 6.2 Stationary, grace period and break
1. No significant movement and near-zero GPS speed for N minutes [TEST N] → stationary event.
2. The access point turns on; the OLED and page show "STATIONARY: START BREAK?".
3. Grace period G seconds [TEST G]. A break started from the page pauses the timer.
4. If no break starts in time, an alert is sent through the phone app (D11).
5. Break length has a maximum [TEST]; after it, the timer resumes.
6. The access point stays on during the break (D20).

**Safety note:** the grace period is the only protection if the user is injured and can't respond, so the alert is always sent.

### 6.3 Off-route
- Distance from the fix to the nearest route segment.
- Alert after M seconds outside the corridor [TEST corridor and M].
- Corridor set from measured GPS scatter at the site.
- Altitude is secondary only. Don't use it to confirm the route, because elevation data is about ±7 m.

### 6.4 Overdue check
- Duration estimate after M ended trips [TEST M]: duration ≈ a × distance + b × elevation gain, fitted from trip history.
- Overdue when elapsed time exceeds the estimate by a margin [TEST, for example 20% plus 10 minutes].
- Sequence: loud alarm on the phone; access point on; "OVERDUE: ARE YOU OK?" on the OLED and page; 5-minute answer window with "I'm OK" or "Need help"; "I'm OK" resets the check; no answer or "Need help" sends the alert.
- Pauses during a break.

### 6.5 Alert rules
- Cooldown per alert type [TEST]
- Each alert has an ID; the phone app does not send duplicates
- Alerts appear on the OLED and the page as well as going to the phone app
- Undelivered alerts are queued and sent when the phone reconnects

### 6.6 Classifier (machine learning, course lab pipeline)
- **Learning type:** supervised. Each window is one example, labelled FALL or NOT FALL from the recorded sessions.
- **Inputs:** the N features from 5.3, as float32 values in a [1, N] tensor. The lab uses [1, 2]; the fall model uses the feature count set by the project.
- **Architecture:** two hidden layers of 16 ReLU units each, and one sigmoid output. This is the lab architecture with a different input size.
- **Training:** Colab or local Python 3.11, with TensorFlow CPU 2.15.1 as pinned in the lab. Split by session 60/20/20 for training, validation and test (Section 10.3). Only training data updates weights.
- **Export:** `classifier_float32.tflite`, then `tools/tflite_to_cc.py` to produce `model_data.cc`. The firmware uses the same pinned TensorFlow Lite Micro library as the lab.
- **Verification:** compare board predictions with `desktop_predictions.csv` on the same recordings. Test accuracy is reported separately from accuracy on the board.
- **Evaluation:** confusion matrix, accuracy, precision, recall, F1 on the test sessions only. Recall for FALL is primary.
- **Limit:** a model trained on a few people and surfaces may not generalise. State this in the report.

---

## 7. Map Screens

### 7.1 OLED map
- Linear projection from latitude and longitude to pixels, using the route's bounding box and a fixed scale [TEST scale, for example 5 m per pixel]
- User's smoothed position at the centre
- Route segments drawn near the last matched index, clipped to the screen
- Dot for position; triangle on the route pointing in the forward direction, from the matched index trend. GPS heading above walking speed
- Redraw about once per second

### 7.2 Page map
- The route and position drawn on a canvas in the browser
- Position from `/status` about once a second

---

## 8. Functional Requirements

| ID | Requirement | Tier |
|---|---|---|
| FR-01 | Read IMU at about 50 Hz and GPS at about 1 Hz | 1 |
| FR-02 | Compute window features on the board | 1 |
| FR-03 | Run the TFLite Micro classifier and output FALL or NOT FALL per window | 1 |
| FR-04 | Show the state on the OLED | 1 |
| FR-05 | Log features, labels and predictions to flash | 1 |
| FR-06 | Log per-window inference time (`invoke_us`) and sample age (`age_us`) to check NFR-01 | 1 |
| FR-07 | Show "WAITING FOR ROUTE" on boot, or first-boot instructions when the flag is false | 2 |
| FR-08 | Accept a route file from the page, with checksum; store and list routes | 2 |
| FR-09 | Accept route ID and mode from the page | 2 |
| FR-10 | Loading screen while the route is read and the GPS fix is checked | 2 |
| FR-11 | Centred OLED map with route, position and triangle | 2 |
| FR-12 | Page map with route and position | 2 |
| FR-13 | Off-route alert after M seconds | 2 |
| FR-14 | Stationary event after N minutes; access point on; break prompt | 2 |
| FR-15 | Break from the page during grace period; maximum length; end break | 2 |
| FR-16 | Alert if no break starts in the grace period | 2 |
| FR-17 | Access point rules (5.6) | 2 |
| FR-18 | Turn access point off from the page | 2 |
| FR-19 | Send FALL, OFF-ROUTE, STATIONARY and OVERDUE events to the phone | 2 |
| FR-20 | Demo: Tasker on the phone sends an SMS with event type and coordinates from the board's `/alert` endpoint. Field design: the Pixel 7 app does this | 2 |
| FR-21 | Store ended trips; estimate duration after M trips; overdue check | 2 |
| FR-22 | Overdue prompt with phone alarm, 5-minute answer window, then alert | 2 |
| FR-23 | Trip checkpoints; close unfinished trip after power loss | 2 |
| FR-24 | Reset from the page (not during a trip); switch-off message | 2 |

---

## 9. Non-Functional Requirements

| ID | Requirement |
|---|---|
| NFR-01 | Classification per window under 100 ms on the board [TEST, lab reports `invoke_us`] |
| NFR-02 | Core monitoring continues if the phone or access point is off |
| NFR-03 | Route files, logs and first-connection flag survive reset |
| NFR-04 | Route upload completes without manual retry for a typical route [TEST] |
| NFR-05 | Alerts are not repeated within the cooldown |
| NFR-06 | The access point uses WPA2 and follows 5.6 |
| NFR-07 | Code and lab submission are in a GitHub repository with a README; no `.pio`, `.venv` or compiler packages committed |

---

## 10. Data and Evaluation

### 10.1 Lab data
The lab uses 1000 generated 2-D points: 640 training, 160 validation, 200 held-out test. Only training data updates weights. Lab accuracy reports are measured on the held-out set.

### 10.2 Fall data
| Label | Activities |
|---|---|
| FALL | Controlled falls onto a padded surface, forward, backward, sideways |
| NOT FALL | Walking, running, sitting, standing up, stairs, placing the board down, stopped |
| Bike | Turning and leaning at speed, to test false positives |

Targets: at least 20 falls and 40 non-falls, 30 to 60 seconds each. At least two people and two surfaces. A padded surface and a bike still need to be arranged (Section 15).

### 10.3 Split
- Training 60%, validation 20%, test 20%, split by session, not by window
- Test sessions are used once, for the final report

### 10.4 Metrics
- Confusion matrix; accuracy, precision, recall, F1
- Recall for FALL is primary
- False alarms per hour for stationary and bike cases

---

## 11. Implementation Plan

Dates are for the two weeks before the presentation on Thursday 3 December. Each phase has an exit check.

| Phase | Work | Exit check |
|---|---|---|
| 1 | Sensor sketch: IMU, GPS and BME280 to serial | Values change when moved; GPS fix outdoors |
| 2 | Logging to flash at 50 Hz; serial dump | Expected row count |
| 3 | Record the labelled fall dataset | Targets reached; files load in Python |
| 4 | Train the fall model with the lab pipeline; export | Test recall and confusion matrix |
| 5 | Port the model and features to firmware; OLED state | Board matches laptop predictions on the same recording |
| 6 | Stillness timer, grace period and break logic | Timer triggers; grace period works |
| 7 | Board `/alert` endpoint; Tasker polls it and sends the SMS | SMS arrives with coordinates |
| 8 | Route file, route tracker, off-route detection, OLED map | Off-route alert on a deliberate deviation |
| 9 | Access point and page: upload, select, break, status | Phone joins, uploads and starts a route |
| 10 | Overdue check and trip history | Prompt and alert behave as in 6.4 |
| 11 | Reset and first-boot instructions | Flag, instructions and reset behave as in 5.8 |
| 12 | Page map and OLED polish | Map updates while moving |

**Cut point:** Thursday's demo covers phases 1 to 7. Phases 8 to 12 become design.

**Order rationale:** the fall project is what is presented on 3 December. Phases 1 to 5 come first because the model depends on the recorded data and the board port.

---

## 12. Report and Slides

### 12.1 Report (5 pages, required, D29)
1. Introduction and problem (0.5 page)
2. System design and hardware (1 page)
3. Data collection and labelling (0.75 page)
4. Model: neural network, features, training and export; the bike case (1 page)
5. Results: confusion matrix, metrics, threshold (1 page)
6. Route tracking, stationary grace period and access point design, as built or designed (0.5 page)
7. Limitations and future work (0.5 page)
8. Conclusion (0.25 page)


### 12.2 Slides (10 slides, 5 to 10 minute talk, plan for 5)
1. Title
2. Problem: falls and getting lost outdoors
3. Hardware and sensors
4. Data collection and labelling
5. Model: neural network and why the bike case needs duration
6. Results: confusion matrix and metrics
7. Live demo: fall detected on the OLED and alert to the Pixel 7
8. Stationary, grace period and alert
9. Design: route, break, overdue and reset (diagram or screenshot)
10. Limitations and future work

---

## 13. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Too little time before 3 December for the project | Demo incomplete | Tier 1 demo first; rest as design |
| Too few falls recorded | Weak model | Record early; padded surface; bike |
| Bike lean triggers false falls | False alarms | Stillness and tilt features; test on a bike |
| GPS scatter wider than corridor | False off-route alerts | Measure scatter; widen corridor |
| Phone drops the board's Wi-Fi, or Tasker fails on the day | SMS not sent | Test the full path the day before; OLED alert as backup |
| Phone switches away from a network with no internet | Page disconnects | Test; OLED alert as backup |
| Injured user doesn't respond | Alert delayed | Alert always sent after grace period or window |
| Model doesn't run on the board (memory or operators) | Demo fails | Keep model small; follow lab error guide; arena size |
| Flash size unclear (8 or 16 MB) | Storage assumptions wrong | Check the board's flash on first upload |
| Power bank switches off at low draw | Board loses power | Test with real load |
| Battery life short | Trip not covered | Measure; larger power bank |
| Anyone nearby joins the network | Unauthorised page access | WPA2; access point off by rules |
| Route data licence or limits | Downloads blocked | Check OSM and Open Topo Data terms; cache |

---

## 14. SMS and Alarm (decided)

- **SMS, demo (D11):** Tasker on the phone polls `GET /alert` on the board's Wi-Fi (192.168.4.1) and sends the SMS through the phone's cellular network. The board needs no internet.
- **SMS, field design (D11):** the Pixel 7 app receives the alert over Bluetooth Low Energy and sends the SMS. The board has no SIM and no internet in the field.
- **Alarm (D30):** the phone's sound. The board has no buzzer.

---

## 15. Remaining Actions

Answered questions have been removed from this spec. These remain:

1. **Presentation time:** confirm the exact time on Thursday 3 December.
2. **Flash size:** check whether the board has 8 MB or 16 MB flash on first upload.
3. **Bike and padded surface:** arrange both for the fall recordings.
4. **Reset data (D25):** confirm the default (keep trip history and routes), or ask for a full wipe.
5. **Tasker test:** confirm the phone keeps the board's Wi-Fi with no internet, and that Tasker's HTTP request and Send SMS both work on it.

---

## 16. Next Steps

1. Confirm the presentation time.
2. Project phase 1: sensor sketch, then recording the fall dataset.
