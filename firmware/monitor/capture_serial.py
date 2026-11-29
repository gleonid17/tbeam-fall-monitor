"""Reads the board's USB serial output for 60 seconds and saves it to serial_log.txt (next to this file).
Press the RESET button on the board right after this starts, so the boot messages (nn: ready ...) are captured."""
import sys, time, os
from serial.tools import list_ports
import serial
here = os.path.dirname(os.path.abspath(__file__))
out = open(os.path.join(here, "serial_log.txt"), "w", encoding="utf-8")
def log(s):
    print(s); out.write(s + "\n"); out.flush()
port = None
t0 = time.time()
while time.time() - t0 < 30 and not port:
    for p in list_ports.comports():
        if p.vid == 0x303A or "USB" in (p.description or "") or "Espressif" in (p.manufacturer or ""):
            port = p.device
    if not port:
        time.sleep(1)
if not port:
    log("no serial port found: " + ", ".join(f"{p.device} {p.description}" for p in list_ports.comports()))
    sys.exit(1)
log("port " + port)
ser = serial.Serial(port, 115200, timeout=0.5)
log("capturing 60 s, press RESET on the board now")
end = time.time() + 60
while time.time() < end:
    line = ser.readline()
    if line:
        log(line.decode("utf-8", "replace").rstrip())
log("done")
