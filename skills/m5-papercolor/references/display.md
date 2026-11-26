# Display

E Ink Spectra 6 panel, 400x600, driven by M5GFX (`Panel_ED2208`). Use it through `M5.Display`.

## Colours

The driver has no palette-index API. Draw in RGB and it picks the nearest of six values:

| Colour | RGB to draw with | Panel code |
|---|---|---|
| Black | `0x000000` | 0 |
| White | `0xFFFFFF` | 1 |
| Yellow | `0xFFF338` | 2 |
| Red | `0xBF0000` | 3 |
| Blue | `0x6440FF` | 5 |
| Green | `0x438A1C` | 6 |

Codes 4 and 7 are unused. Constants such as `TFT_RED` map to the right colour by nearest match.

The framebuffer is 24-bit RGB, 720,000 bytes in PSRAM. It is reduced to 4 bits per pixel only while being sent to the panel.

## Colour modes

Set with `M5.Display.setEpdMode()`:

| Mode | Behaviour |
|---|---|
| `epd_quality` (default) | Pattern dither, strong |
| `epd_text` | Pattern dither, weaker |
| `epd_fast` | Bayer dither |
| `epd_fastest` | No dither, nearest colour |

Use `epd_fastest` for text, UI and images that were already dithered on the host; otherwise solid fills get speckled. The mode changes only the transfer time (about 0.25 s against 0.9 s), never the refresh time.

## Rotation

| `setRotation` | Size | Upright when |
|---|---|---|
| 0 | 400x600 portrait | USB port at the bottom |
| 1 | 600x400 landscape | USB port on the right |
| 2, 3 | Same sizes, turned 180° | Not checked on the device |

## Refresh behaviour

- **Duration:** 14.7 to 14.9 s for every refresh, measured over 100+ refreshes. Colour content and area make no difference.
- **`display()` does not wait.** It sends the framebuffer (about 0.25 s) and returns; the panel then refreshes by itself. Wait with `waitDisplay()` or poll `displayBusy()`.
- **The loop keeps running** during a refresh. Buttons, LEDs, Wi-Fi and audio work normally.
- **Partial updates save no time.** `display()` sends only the changed rectangle and the rest of the image stays untouched with no ghosting, but the refresh still takes about 15 s.
- **Drawing during a refresh is safe.** The driver reads the framebuffer only inside `display()`. The next `display()` waits for the panel to be free.
- **No fast or black-and-white waveform** is exposed by the driver.
- **The image persists** through reset, reflash and power-off.

## Required start-up

```cpp
auto cfg = M5.config();
cfg.clear_display = false;         // true: M5.begin() blocks ~31 s on a white refresh
M5.begin(cfg);                     // ~0.3 s
M5.Display.setAutoDisplay(false);  // default is on: each draw call would start a refresh
M5.Display.setEpdMode(epd_mode_t::epd_fastest);
```

With auto display on, every separate draw call starts a 15 s refresh and the next call blocks until it ends. Either turn it off and call `display()` once, or wrap all drawing in `startWrite()` / `endWrite()`.

## Fonts and legibility

Checked by eye on the panel:

| Item | Result |
|---|---|
| `fonts::Font2` (16 px), `FreeSans9pt7b` and larger | Comfortable |
| `fonts::Font0` (8 px) | Readable, but hard |
| Black, red, blue, green text on white | Readable |
| Yellow text on white | Not readable |
| White text on black or blue | Readable |
| 1, 2 and 3 px lines | Visible |

The built-in fonts are not anti-aliased, which is what this panel needs.

Larger fonts in M5GFX, taken from the library sources and not checked by eye: `FreeSansBold18pt7b`, `DejaVu40`, `DejaVu56`, `DejaVu72`, and the digit fonts `Font7` and `Font8`. `setTextSize()` scales the glyph bitmaps. These fonts cover ASCII only, so there is no degree sign: draw a small circle.

## Host-side images

`assets/host` converts any image to the panel format. See `push-api.md` for the file format and the main `SKILL.md` for which conversion suits which content.
