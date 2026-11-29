# EPL428 fall-data logger (T-Beam S3 Supreme)

Records raw accelerometer + gyroscope data (100 Hz) to the board's flash, one file per trial.
Built from LilyGO's own repository files (board definition, `utilities.h`, `LoRaBoards.*`).

**Status: written but not yet compiled or run on a board.** The first build and the first test
recording are the real test. Send me any compile error or odd behaviour.

## 1. First upload
1. Unzip, open the `fall_logger` folder in VS Code (PlatformIO installed), wait for it to finish setting up.
2. Plug the board in with a data USB cable, click Upload (arrow button).
   If the upload cannot connect: hold the BOOT button, plug in USB, release, upload again.
3. Open the Serial Monitor (115200). At start-up it prints which GPS module was found
   ("UBlox" or "L76K") and the chip info. Note both. Close the monitor afterwards.
4. The OLED should show `READY` and `next 0001`.

## 2. Using it
- **Hold BOOT for about half a second** to start a recording (OLED: `REC`, elapsed time).
- Hold BOOT again to stop. OLED shows `SAVING`, then `READY` and `saved NNKB`.
- Trial number on the OLED during recording = file number (`t0007.bin` is `trial 0007`).
  Write it on your log sheet straight away.
- `late N` on the OLED counts missed samples. It should stay at 0 or very small.
- Power: USB from the laptop or a power bank. Nothing is saved until you stop, so stop before unplugging.
  Maximum recording is 20 minutes (60 seconds if the board has no PSRAM, which would print a warning).

## 3. Getting the data to the laptop
```
pip install pyserial numpy
python tools/fl_tool.py pull            # copies, checks, decodes to data/csv, makes data/labels.csv
python tools/fl_tool.py pull --delete   # same, and frees the board once files verified OK
```
Close the PlatformIO serial monitor first. `pull` prints OK / CHECK / BAD per file with row count,
sample rate, gaps and peak acceleration. Never delete a trial because it went wrong: mark it
BAD in `data/labels.csv` and redo it.

## 4. Test before the real session
1. Record 20 s: lie the board flat for 5 s, pick it up, shake it, put it down.
2. `pull`. Expect rate about 100 Hz, `median |a|` about 1.0 g, max `|a|` well above 1 g from the shake.
3. If anything is off, stop and send me the output.

## Storage
About 5.9 MB of flash for logs. A recording costs about 1.6 KB per second (a 25 s trial is about 40 KB,
a 12 minute ride about 1.2 MB). `pull --delete` between batches.

## File format
32-byte header (`FALLLOG1`, rate, scale factors, trial), then 16-byte records:
`uint32 t_ms, int16 ax ay az gx gy gz`. Accel range +-16 g, gyro range +-1024 dps.
