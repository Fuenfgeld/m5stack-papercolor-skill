"""Send timed commands to the PaperColor over USB CDC while logging everything.

Usage: python serial_session.py PORT SECONDS [--reset] [--eol] [--stamp] [AT:CMD ...]
  AT:CMD   send CMD AT seconds after start, e.g. 20:n 50:n (single-char commands)
  --eol    append "\\n" to every CMD (line commands such as 'read' or 'draw')
  --stamp  prefix every received line with the host wall-clock time [HH:MM:SS.mmm]
  CMD may contain {now}, replaced at send time by the host local time
  "YYYY-MM-DD HH:MM:SS" (rounded to the next whole second, sent on that boundary),
  e.g. '30:settime {now}'. Quote CMDs that contain spaces.
"""

import datetime
import sys
import time

import serial


def _expand(cmd: str) -> str:
    """Replace {now}; waits for the next whole second so the value is exact when sent."""
    if "{now}" not in cmd:
        return cmd
    target = datetime.datetime.now().replace(microsecond=0) + datetime.timedelta(seconds=1)
    while datetime.datetime.now() < target:
        time.sleep(0.001)
    return cmd.replace("{now}", target.strftime("%Y-%m-%d %H:%M:%S"))


def _stamp() -> str:
    return datetime.datetime.now().strftime("[%H:%M:%S.%f")[:-3] + "] "


def main() -> None:
    port, seconds = sys.argv[1], float(sys.argv[2])
    reset = "--reset" in sys.argv
    eol = "\n" if "--eol" in sys.argv else ""
    stamp = "--stamp" in sys.argv
    plan = sorted(
        (float(a.split(":", 1)[0]), a.split(":", 1)[1]) for a in sys.argv[3:] if ":" in a and not a.startswith("--")
    )
    ser = serial.Serial(port, 115200, timeout=0.05)
    if reset:
        ser.dtr = False
        ser.rts = True
        time.sleep(0.1)
        ser.rts = False
    start = time.time()
    pending = ""
    while time.time() - start < seconds:
        if plan and time.time() - start >= plan[0][0]:
            _, cmd = plan.pop(0)
            text = _expand(cmd)
            sys.stdout.write(f"\n{_stamp() if stamp else ''}>>> host sends '{text}' at +{time.time() - start:.1f}s\n")
            ser.write((text + eol).encode())
        try:
            data = ser.read(4096)
        except serial.SerialException:
            ser.close()
            time.sleep(0.5)
            ser = serial.Serial(port, 115200, timeout=0.05)
            continue
        if not data:
            continue
        text = data.decode("utf-8", errors="replace")
        if not stamp:
            sys.stdout.write(text)
        else:
            pending += text
            *lines, pending = pending.split("\n")
            for line in lines:
                sys.stdout.write(_stamp() + line + "\n")
        sys.stdout.flush()
    if pending:
        sys.stdout.write((_stamp() if stamp else "") + pending + "\n")


if __name__ == "__main__":
    main()
