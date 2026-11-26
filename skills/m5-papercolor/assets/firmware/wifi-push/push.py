#!/usr/bin/env python3
"""Push a PC6F framebuffer (.bin) to the PaperColor and wait until it is on the panel.

Usage: push.py IMAGE.bin [--host papercolor.local] [--token TOKEN] [--timeout 90]

Exit codes: 0 shown, 1 rejected by the device / HTTP error, 2 timeout, 3 superseded
(a newer upload replaced this one before it was refreshed).
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Any

TOKEN_HEADER = "X-PaperColor-Token"
PC6F_SIZE = 120012
POLL_INTERVAL_S = 0.5
HTTP_TIMEOUT_S = 30.0
# A /status poll normally answers in <1 s, but on Wi-Fi a request occasionally hangs
# (seen once for 30 s). Polls use a short timeout and are retried until the deadline.
POLL_TIMEOUT_S = 5.0


class PushError(Exception):
    """The device rejected the upload or could not be reached."""


@dataclass(frozen=True)
class PushResult:
    seq: int
    upload_s: float  # HTTP round trip of POST /image
    wait_start_s: float  # from 202 until the device reported this seq refreshing
    total_s: float  # from start of POST until shown
    device_refresh_ms: int
    superseded: bool
    status: dict[str, Any]


def _request(
    url: str, data: bytes | None = None, token: str | None = None, timeout_s: float = HTTP_TIMEOUT_S
) -> dict[str, Any]:
    headers = {"Content-Type": "application/octet-stream"} if data is not None else {}
    if token:
        headers[TOKEN_HEADER] = token
    req = urllib.request.Request(url, data=data, headers=headers, method="POST" if data is not None else "GET")
    try:
        with urllib.request.urlopen(req, timeout=timeout_s) as resp:
            return dict(json.loads(resp.read()))
    except urllib.error.HTTPError as exc:
        body = exc.read().decode("utf-8", "replace")
        raise PushError(f"HTTP {exc.code}: {body}") from exc
    except (urllib.error.URLError, TimeoutError) as exc:
        raise PushError(f"cannot reach {url}: {exc}") from exc


def get_status(host: str, timeout_s: float = HTTP_TIMEOUT_S) -> dict[str, Any]:
    """Return the device's GET /status JSON."""
    return _request(f"http://{host}/status", timeout_s=timeout_s)


def push(path: Path, host: str, token: str | None, timeout_s: float) -> PushResult:
    """Upload ``path`` and poll /status until its refresh completes."""
    payload = path.read_bytes()
    # Cheap local check: a wrong file costs a ~7 s upload (or a reset for >240 KB) otherwise.
    if len(payload) != PC6F_SIZE or payload[:4] != b"PC6F":
        raise PushError(f"{path} is not a PC6F file ({len(payload)} bytes, expected {PC6F_SIZE} starting with PC6F)")
    t0 = time.monotonic()
    accepted = _request(f"http://{host}/image", data=payload, token=token)
    t_accepted = time.monotonic()
    seq = int(accepted["seq"])
    t_started: float | None = None
    while time.monotonic() - t0 < timeout_s:
        try:
            status = get_status(host, timeout_s=POLL_TIMEOUT_S)
        except PushError as exc:  # already accepted: a failed poll is not a rejection
            print(f"warning: status poll failed, retrying: {exc}", file=sys.stderr)
            time.sleep(POLL_INTERVAL_S)
            continue
        if t_started is None and status.get("refreshing_seq") == seq:
            t_started = time.monotonic()
        shown = int(status.get("shown_seq", 0))
        if shown >= seq:
            now = time.monotonic()
            return PushResult(
                seq=seq,
                upload_s=t_accepted - t0,
                wait_start_s=(t_started or now) - t_accepted,
                total_s=now - t0,
                device_refresh_ms=int(status.get("last_refresh_ms", 0)),
                superseded=t_started is None,  # never seen refreshing: a newer upload replaced it
                status=status,
            )
        time.sleep(POLL_INTERVAL_S)
    raise TimeoutError(f"seq {seq} not shown after {timeout_s:.0f} s")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("image", type=Path, help="PC6F file (400x600, 120012 bytes)")
    parser.add_argument("--host", default="papercolor.local", help="device host or IP")
    parser.add_argument("--token", default=os.environ.get("PAPERCOLOR_TOKEN"), help="shared secret, if enabled")
    parser.add_argument("--timeout", type=float, default=90.0, help="seconds to wait for the refresh")
    args = parser.parse_args()
    try:
        result = push(args.image, args.host, args.token, args.timeout)
    except (PushError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    except TimeoutError as exc:
        print(f"timeout: {exc}", file=sys.stderr)
        return 2
    print(
        f"seq={result.seq} upload_s={result.upload_s:.2f} wait_start_s={result.wait_start_s:.2f} "
        f"device_refresh_ms={result.device_refresh_ms} total_s={result.total_s:.2f} "
        f"superseded={int(result.superseded)} images_shown={result.status.get('images_shown')}"
    )
    return 3 if result.superseded else 0


if __name__ == "__main__":
    sys.exit(main())
