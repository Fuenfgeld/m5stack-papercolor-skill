---
name: m5-papercolor
description: Use the M5Stack PaperColor (SKU C151, ESP32-S3 with a 4-inch E Ink Spectra 6 six-colour e-paper display, 400x600). Covers both showing content on it (render an image, text card, chart or dashboard and push it over Wi-Fi) and writing firmware for it with PlatformIO (display, buttons, RGB LEDs, SHT40, RTC, battery, speaker, microphone). Use this skill whenever the user mentions PaperColor, M5Stack e-paper or e-ink colour displays, Spectra 6, ED2208 / EL040EF1, or wants to put text, images, status or sensor data on such a display, even if they do not name the board exactly.
---

# M5Stack PaperColor

A battery-powered ESP32-S3 board with a 400x600 six-colour e-paper panel. Everything below was measured on a real device; where something was not tested, it says so.

## The constraints that shape everything

| Fact | Consequence |
|---|---|
| A refresh takes about 15 s, whatever the area | No animation, no live counters. Design glanceable pages and update only when content changes |
| Six colours only: black, white, red, yellow, blue, green | Everything else is dithered or snapped to one of these |
| No touch screen; three buttons (A, B, C) | At most three button actions per page |
| The image stays on the panel with power off | A page can outlive the firmware; the board can sleep between updates |
| Portrait 400x600 is upright with USB at the bottom; landscape 600x400 with USB on the right | Pick the orientation first |

## Choose a path

- **Show content on a board that already runs the `wifi-push` firmware** → "Show content" below. No firmware work needed.
- **Make the board do something itself** (sensors, buttons, sound, sleep) → "Write firmware" below.
- **New board?** Flash `assets/firmware/wifi-push` first (see "Write firmware"), then use "Show content".

## Show content

Render on the host, then push the result. The host tool lives in `assets/host` and runs with [uv](https://docs.astral.sh/uv/). `<skill>` below is this skill's folder; the first run creates a `.venv` inside it.

```bash
PC="uv run --project <skill>/assets/host papercolor"

# Text: rendered 1-bit in exact panel colours
$PC card --title "Build status" --body "main: passing" --accent blue --orientation landscape -o out/card

# Flat graphics (charts, diagrams, UI): no dithering
$PC convert chart.png --dither none -o out/chart

# Photos: dithered (default is Floyd-Steinberg)
$PC convert photo.jpg --fit cover -o out/photo

# Each command above writes out/<name>.png, .bin and .preview.png. Push the .bin:
python3 <skill>/assets/firmware/wifi-push/push.py out/card.bin --host papercolor.local
```

`push.py` exits 0 once the image is on the panel (about 21 s: upload plus refresh), 1 if rejected, 2 on timeout, 3 if a newer upload replaced it. `GET http://papercolor.local/status` reports state, battery and signal. If the name does not resolve, use the IP address from the board's boot screen. If the board was built with a token, add `--token`. Protocol details: `references/push-api.md`.

- **One image at a time.** The firmware shows only the latest upload and stores nothing; its buttons do nothing. To cycle through pages, push them from the host one after another, waiting for exit 0 each time. After a restart the board shows its status screen until the next push.
- **Orientation.** `convert` picks portrait or landscape from the input's shape unless `--orientation` is given. Draw landscape sources at 600x400 and portrait at 400x600. The `.png` and `.preview.png` are upright as viewed; only the `.bin` is rotated for the panel.
- **Preview.** Look at the `.preview.png` before pushing; it approximates the panel's duller colours. Its palette is an estimate, not a calibration.
- **`card`** takes line breaks in `--body`, wraps long lines and uses fixed font sizes. `--accent` colours the top bar and the rule under the title.

For charts and custom layouts, draw the image yourself with exact colours and no anti-aliasing, then convert it without dithering:

```python
from PIL import Image, ImageDraw, ImageFont

img = Image.new("RGB", (600, 400), "white")
d = ImageDraw.Draw(img)
d.fontmode = "1"                                   # 1-bit text, no grey edges
font = ImageFont.truetype("DejaVuSans.ttf", 18)
d.rectangle((60, 120, 140, 340), fill=(255, 0, 0))
d.text((60, 350), "Billing", fill="black", font=font)
img.save("chart.png")
```

Run it with `uv run --project <skill>/assets/host python chart.py`, which provides Pillow.

### Design rules

These come from looking at the real panel:

- **Text:** font size at least 16 px; 8 px is readable but hard. Draw it without anti-aliasing (`card` does), because grey edge pixels turn into speckle.
- **Yellow:** fills and accents only. Yellow text or thin lines on white are unreadable.
- **Flat colours:** use only black, white, red, yellow, blue and green with `--dither none`, so fills stay solid. Pure primaries such as `(255, 0, 0)` and the panel's own values give the same result.
- **Charts:** use red, blue, green, yellow and black, one per series; a single series can share one colour. Orange, purple, pink, brown and pastels have no match: they are silently snapped to the nearest panel colour. `convert` prints a `warning:` line only when two input colours end up the same or a region vanishes into the background; its exit code stays 0, so read the output.
- **Photos:** dither them. They are recognisable but grainy; do not put small text inside a dithered image.
- **Lines:** 1 px lines are visible.
- **Updates:** changing one small box still costs the full 15 s, so batch all changes into one refresh.

## Write firmware

PlatformIO with M5Unified and M5GFX. Start from the closest project in `assets/firmware/`:

| Project | What it shows |
|---|---|
| `display-test` | Colours, fonts, rotation, timed refreshes |
| `wifi-push` | HTTP server that receives images; the firmware behind "Show content" |
| `buttons-sensors` | Buttons, SHT40, RTC, RGB LEDs, battery, key=value logging |
| `audio` | Speaker tones, microphone recording, recordings sent to the host |

```bash
cd assets/firmware/<project>
pio run -t upload                                   # enters download mode over USB by itself
uv run --with pyserial python <skill>/scripts/serial_capture.py 60 /dev/ttyACM0 --reset
```

Every sketch needs this start-up, or the display blocks for tens of seconds:

```cpp
auto cfg = M5.config();
cfg.clear_display = false;                       // true blocks M5.begin() for ~31 s
M5.begin(cfg);
M5.Display.setAutoDisplay(false);                // else every draw call starts a 15 s refresh
M5.Display.setEpdMode(epd_mode_t::epd_fastest);  // no dithering: exact colours stay solid
M5.Display.setRotation(0);                       // 0 = portrait 400x600, 1 = landscape 600x400

M5.Display.fillScreen(0xFFFFFF);
M5.Display.setTextColor(0x000000);
M5.Display.drawString("Hello", 20, 20);
M5.Display.display();                            // returns at once; the refresh runs ~15 s
M5.Display.waitDisplay();                        // or poll displayBusy() and keep working
```

Draw with these RGB values to get exact panel colours: black `0x000000`, white `0xFFFFFF`, red `0xBF0000`, yellow `0xFFF338`, blue `0x6440FF`, green `0x438A1C`.

The board is new and library APIs for it move. Check the sources PlatformIO downloads into `.pio/libdeps/` before relying on memory, and keep the library commits pinned as in the bundled `platformio.ini` files.

Set the rotation once after start-up and redraw the whole page each time; tracking changed areas saves nothing. The first build downloads the libraries from GitHub.

Wi-Fi credentials go in `include/secrets.h` (copy `secrets.h.example`), which the project's `.gitignore` excludes. Never print or commit it.

## References

Read the one that matches the task:

- `references/hardware.md` — pin map, I2C addresses, power rails, PlatformIO settings.
- `references/display.md` — display API, refresh behaviour, colour modes, timings.
- `references/push-api.md` — HTTP API of `wifi-push` and the `PC6F` image file format.
- `references/peripherals.md` — buttons, RGB LEDs, SHT40, RTC, battery.
- `references/audio.md` — speaker and microphone.
- `references/gotchas.md` — problems that cost real debugging time. Read before debugging anything odd.
