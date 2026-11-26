"""Capture USB-CDC serial output from the PaperColor for a fixed time.

Reopens the port if it disappears (the USB-Serial/JTAG port re-enumerates on reset).
Usage: python serial_capture.py SECONDS [PORT] [--reset]
  --reset  pulse RTS after opening to restart the firmware (USB-Serial/JTAG reset).
"""

import sys
import time

import serial


def main() -> None:
    seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30.0
    args = [a for a in sys.argv[2:] if not a.startswith("--")]
    port = args[0] if args else "/dev/ttyACM0"
    reset = "--reset" in sys.argv
    deadline = time.time() + seconds
    ser = None
    while time.time() < deadline:
        if ser is None:
            try:
                ser = serial.Serial(port, 115200, timeout=0.2)
                if reset:
                    ser.dtr = False
                    ser.rts = True
                    time.sleep(0.1)
                    ser.rts = False
                    reset = False
            except (serial.SerialException, OSError):
                time.sleep(0.2)
                continue
        try:
            data = ser.read(4096)
        except (serial.SerialException, OSError):
            ser.close()
            ser = None
            sys.stdout.write(f"\n[capture {time.strftime('%H:%M:%S')}] port lost, reopening\n")
            continue
        if data:
            text = data.decode("utf-8", errors="replace")
            stamp = time.strftime("%H:%M:%S")
            sys.stdout.write(text.replace("\n", f"\n[{stamp}] ") if False else text)
            sys.stdout.flush()


if __name__ == "__main__":
    main()
