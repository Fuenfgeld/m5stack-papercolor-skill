#!/usr/bin/env python3
"""Host side of the PaperColor audio firmware (stdlib only; POSIX serial via termios).

Usage:
  host_audio.py PORT cmd "rec 3"           send one command, print output until evt=done
  host_audio.py PORT dump OUT.wav          fetch the last recording as a WAV file
  host_audio.py PORT record SECONDS OUT.wav   "rec SECONDS", then dump

The device frames a dump as (see src/wav_dump.h):
  =====WAV-BEGIN bytes=<n> rate=<hz> lines=<L> crc32=<hex>=====
  WAV <index> <base64 of 57 bytes>
  =====WAV-END lines_sent=<k>=====
USB CDC on this board can drop lines, so missing indices are requested again with
"dump <first> <count>" and the assembled file is checked against crc32.

Opening the port does not reset the board (DTR/RTS are asserted together, HUPCL is
cleared so closing does not toggle them either).
"""

from __future__ import annotations

import argparse
import base64
import binascii
import os
import re
import select
import sys
import termios
import time
import tty
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Final

BYTES_PER_LINE: Final = 57
BEGIN_RE: Final = re.compile(
    r"=====WAV-BEGIN bytes=(\d+) rate=(\d+) lines=(\d+) crc32=([0-9a-fA-F]{8})====="
)
END_RE: Final = re.compile(r"=====WAV-END lines_sent=(\d+)=====")
LINE_RE: Final = re.compile(r"^WAV (\d+) ([A-Za-z0-9+/=]+)$")
DONE_RE: Final = re.compile(r"evt=done cmd=(\S*) ok=(\d)")


class DeviceError(RuntimeError):
    """The device did not answer as expected."""


class SerialPort:
    """Minimal raw serial port on a POSIX tty (USB CDC ignores the baud rate)."""

    def __init__(self, path: str) -> None:
        self._fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        tty.setraw(self._fd)
        attrs = termios.tcgetattr(self._fd)
        attrs[2] = (attrs[2] & ~termios.HUPCL) | termios.CLOCAL | termios.CREAD
        attrs[4] = attrs[5] = termios.B115200
        termios.tcsetattr(self._fd, termios.TCSANOW, attrs)
        self._buffer = b""

    def close(self) -> None:
        os.close(self._fd)

    def write_line(self, text: str) -> None:
        data = (text + "\n").encode("ascii")
        while data:
            _, writable, _ = select.select([], [self._fd], [], 1.0)
            if writable:
                data = data[os.write(self._fd, data) :]

    def read_line(self, deadline: float) -> str | None:
        """Next complete line (without EOL) or None when the deadline passes."""
        while b"\n" not in self._buffer:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            readable, _, _ = select.select([self._fd], [], [], remaining)
            if readable:
                try:
                    chunk = os.read(self._fd, 65536)
                except BlockingIOError:
                    continue
                if not chunk:
                    raise DeviceError("serial port closed (device reset or unplugged?)")
                self._buffer += chunk
        line, _, self._buffer = self._buffer.partition(b"\n")
        return line.decode("utf-8", errors="replace").rstrip("\r")

    def drain(self, quiet_s: float = 0.3) -> None:
        """Discard pending input until the line is quiet for quiet_s."""
        while self.read_line(time.monotonic() + quiet_s) is not None:
            pass
        self._buffer = b""


def run_command(
    port: SerialPort, command: str, timeout_s: float, echo: bool = True
) -> bool:
    """Send a command and wait for its evt=done line; returns the ok flag."""
    port.write_line(command)
    name = command.split()[0]
    deadline = time.monotonic() + timeout_s
    while (line := port.read_line(deadline)) is not None:
        if echo:
            print(line)
        match = DONE_RE.search(line)
        if match and match.group(1) == name:
            return match.group(2) == "1"
    raise DeviceError(f"no 'evt=done cmd={name}' within {timeout_s:.0f} s")


@dataclass
class Dump:
    total: int
    rate: int
    lines: int
    crc32: int
    chunks: dict[int, bytes] = field(default_factory=dict)

    def expected_len(self, index: int) -> int:
        return min(BYTES_PER_LINE, self.total - index * BYTES_PER_LINE)

    def missing_ranges(self) -> list[tuple[int, int]]:
        ranges: list[tuple[int, int]] = []
        index = 0
        while index < self.lines:
            if index in self.chunks:
                index += 1
                continue
            start = index
            while index < self.lines and index not in self.chunks:
                index += 1
            ranges.append((start, index - start))
        return ranges

    def assemble(self) -> bytes:
        return b"".join(self.chunks[i] for i in range(self.lines))


def read_dump(
    port: SerialPort, command: str, dump: Dump | None, timeout_s: float
) -> Dump:
    """Send a dump command and merge the received lines into dump (created from BEGIN)."""
    port.write_line(command)
    deadline = time.monotonic() + timeout_s
    while (line := port.read_line(deadline)) is not None:
        begin = BEGIN_RE.search(line)
        if begin:
            header = Dump(
                int(begin[1]), int(begin[2]), int(begin[3]), int(begin[4], 16)
            )
            if dump is None:
                dump = header
            elif (header.total, header.crc32) != (dump.total, dump.crc32):
                raise DeviceError("recording changed between dump requests")
            continue
        if END_RE.search(line):
            if dump is None:
                raise DeviceError("WAV-END without WAV-BEGIN")
            return dump
        payload = LINE_RE.match(line)
        if payload and dump is not None:
            index = int(payload[1])
            try:
                chunk = base64.b64decode(payload[2], validate=True)
            except binascii.Error:
                continue  # damaged line: it will be requested again
            if index < dump.lines and len(chunk) == dump.expected_len(index):
                dump.chunks[index] = chunk
        elif DONE_RE.search(line) and "ok=0" in line:
            raise DeviceError("device has no recording to dump (record first)")
    raise DeviceError(f"dump did not finish within {timeout_s:.0f} s")


def fetch_wav(port: SerialPort, retries: int) -> bytes:
    dump = read_dump(port, "dump", None, timeout_s=120)
    for _ in range(retries):
        ranges = dump.missing_ranges()
        if not ranges:
            break
        print(
            f"re-requesting {sum(n for _, n in ranges)} missing lines", file=sys.stderr
        )
        for first, count in ranges:
            dump = read_dump(port, f"dump {first} {count}", dump, timeout_s=60)
    if dump.missing_ranges():
        raise DeviceError(f"still missing lines after {retries} retries")
    wav = dump.assemble()
    if zlib.crc32(wav) != dump.crc32:
        raise DeviceError("crc32 mismatch")
    if wav[:4] != b"RIFF" or wav[8:12] != b"WAVE":
        raise DeviceError("payload is not a WAV file")
    print(
        f"ok: {len(wav)} bytes, {dump.rate} Hz, crc32 {dump.crc32:08x}", file=sys.stderr
    )
    return wav


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("port", help="serial device, e.g. /dev/ttyACM0")
    sub = parser.add_subparsers(dest="action", required=True)
    cmd = sub.add_parser("cmd", help="send one command line")
    cmd.add_argument("line")
    cmd.add_argument("--timeout", type=float, default=60.0)
    dump = sub.add_parser("dump", help="save the last recording")
    dump.add_argument("out", type=Path)
    rec = sub.add_parser("record", help="record N seconds, then save")
    rec.add_argument("seconds", type=int)
    rec.add_argument("out", type=Path)
    parser.add_argument("--retries", type=int, default=3)
    args = parser.parse_args()

    port = SerialPort(args.port)
    try:
        port.drain()
        if args.action == "cmd":
            return 0 if run_command(port, args.line, args.timeout) else 1
        if args.action == "record" and not run_command(
            port, f"rec {args.seconds}", args.seconds + 15.0
        ):
            return 1
        args.out.write_bytes(fetch_wav(port, args.retries))
        print(f"saved {args.out}", file=sys.stderr)
        return 0
    except DeviceError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    finally:
        port.close()


if __name__ == "__main__":
    sys.exit(main())
