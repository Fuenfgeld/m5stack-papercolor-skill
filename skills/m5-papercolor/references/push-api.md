# Wi-Fi push API and PC6F format

`assets/firmware/wifi-push` turns the board into a network display. It joins Wi-Fi, announces itself as `papercolor.local` (mDNS) and serves HTTP on port 80.

## Set up

```bash
cd assets/firmware/wifi-push
cp include/secrets.h.example include/secrets.h    # then fill in SSID and password
pio run -t upload
```

The boot screen shows the network state, IP address and hostname. The board needs a 2.4 GHz network.

## `POST /image`

The body is one raw PC6F file. Send `Content-Length`; chunked and multipart uploads are refused.

```bash
curl --data-binary @out/card.bin http://papercolor.local/image
```

| Status | Meaning |
|---|---|
| 202 | Accepted: `{"ok":true,"seq":N,"bytes":120012,"upload_ms":..,"queued_behind_refresh":bool,"supersedes_seq":M}` |
| 400 | Invalid file; the message says why, e.g. `unused colour code 4 at x=75 y=100` |
| 401 | Missing or wrong token (only when a token is set) |
| 411 | Empty body or no `Content-Length` |
| 413 | Body larger than a PC6F file |
| 415 | Multipart form upload |

Errors return `{"ok":false,"status":..,"error":"..."}`. A rejected upload never changes the screen.

**The latest upload wins.** The 202 comes back as soon as the file is validated; the refresh happens afterwards. An upload during a refresh is accepted and shown next. If several arrive while the panel is busy, only the newest is shown and the others are counted as superseded. Clients therefore never need retry loops; compare `seq` with `shown_seq` to learn what happened.

## `GET /status`

Flat JSON. The fields that matter:

| Field | Meaning |
|---|---|
| `display_state` | `idle` or `refreshing` |
| `accepted_seq`, `shown_seq` | Last accepted and last displayed upload |
| `superseded`, `images_shown` | Counters |
| `last_refresh_ms`, `last_decode_ms` | Timings of the last image |
| `last_error` | Last rejected or aborted upload |
| `battery_mv`, `battery_pct` | Battery; the percentage is meaningless on USB |
| `rssi_dbm`, `ip`, `free_heap`, `free_psram` | Health |
| `auth_required` | Whether a token is set |

Trust `/status` over the serial log, which drops lines.

## Token

Define `API_TOKEN` in `secrets.h` to require the header `X-PaperColor-Token` on `POST /image`. Without it, anyone on the network can change the display. The token travels in plain HTTP, and `/status` is always open. The 401 path was not tested on the device.

## Timing

Measured on a slow office network: upload 5 to 15 s, decode 0.15 s, refresh 14.9 s, about 21 s in total. The server handles one connection at a time, so `/status` waits while an upload is in progress. A client that stalls mid-upload blocks the server for about 10 s.

## `push.py`

```bash
python3 push.py IMAGE.bin [--host papercolor.local] [--token T] [--timeout 90]
```

Standard library only. Uploads, then polls `/status` until the image is shown. Exit codes: 0 shown, 1 rejected or HTTP error, 2 timeout, 3 superseded. The token can also come from the `PAPERCOLOR_TOKEN` environment variable.

## PC6F file format

One 400x600 frame at 4 bits per pixel: 120,012 bytes. Integers are little-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `PC6F` |
| 4 | 1 | Version, `1` |
| 5 | 1 | Bits per pixel, `4` |
| 6 | 2 | Width, `400` |
| 8 | 2 | Height, `600` |
| 10 | 2 | Reserved, `0` |
| 12 | 120,000 | Pixels |

- Rows run top to bottom, 200 bytes each.
- In each byte the high nibble is the left pixel.
- Nibble values are the panel codes: 0 black, 1 white, 2 yellow, 3 red, 5 blue, 6 green. Any other value is rejected.
- The frame is always portrait. Landscape content is rotated 90° clockwise before encoding; `papercolor` does this for `--orientation landscape`.

Encoder and decoder: `assets/host/src/papercolor/rawformat.py` and `assets/firmware/wifi-push/src/pc6f.cpp`.

## Host tool

```bash
uv run --project assets/host papercolor convert IN -o STEM [--orientation auto|portrait|landscape]
    [--fit contain|cover|stretch] [--background COLOUR]
    [--dither none|floyd-steinberg|atkinson|jarvis|bayer]
uv run --project assets/host papercolor card --title T (--body TEXT | --body-file F)
    [--accent COLOUR|none] [--orientation portrait|landscape] -o STEM
uv run --project assets/host papercolor compare IN -o sheet.png   # every mode side by side
```

Each run writes `STEM.png`, `STEM.bin` (the PC6F file) and `STEM.preview.png`.

| Content | Setting |
|---|---|
| Charts, diagrams, UI | `--dither none` |
| Photos | default (Floyd-Steinberg) |
| Subject on a plain background | `--dither atkinson` |
| Smooth gradients | `--dither bayer` |

The preview uses estimated panel colours. To calibrate, measure six solid swatches on the panel and pass them with `--measured-palette cal.json` (`{"name": "...", "colors": {"black": [r, g, b], ...}}`).
