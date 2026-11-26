"""Single source of truth for panel geometry, palettes, file format and layout constants."""

from __future__ import annotations

from enum import StrEnum
from typing import Final

from papercolor.colorspace import ColorSpace
from papercolor.palette import Palette, PaletteColor

# --------------------------------------------------------------------------- panel
PANEL_WIDTH: Final = 400  # native (portrait) width in pixels
PANEL_HEIGHT: Final = 600  # native (portrait) height in pixels


class Orientation(StrEnum):
    """Content orientation. Both were confirmed on the real panel.

    PORTRAIT is the native 400x600 frame: content is upright with the device's USB
    port at the BOTTOM. LANDSCAPE content (600x400) is rotated 90 deg clockwise into
    the native frame by :func:`papercolor.pipeline.to_native`; it reads upright when
    the device is held with the USB port on the RIGHT.
    """

    PORTRAIT = "portrait"
    LANDSCAPE = "landscape"


def panel_size(orientation: Orientation) -> tuple[int, int]:
    """(width, height) of the drawable area for an orientation."""
    if orientation is Orientation.PORTRAIT:
        return (PANEL_WIDTH, PANEL_HEIGHT)
    return (PANEL_HEIGHT, PANEL_WIDTH)


# --------------------------------------------------------------------------- palettes
# Device codes follow the usual Spectra 6 controller encoding (code 4 is unused).
# Confirmed on hardware: these PC6F nibble codes equal the panel's native colour
# codes, and the firmware decodes PC6F frames with zero pixel mismatches.
IDEAL_PALETTE: Final = Palette(
    "ideal-srgb",
    (
        PaletteColor("black", 0x0, (0, 0, 0)),
        PaletteColor("white", 0x1, (255, 255, 255)),
        PaletteColor("yellow", 0x2, (255, 255, 0)),
        PaletteColor("red", 0x3, (255, 0, 0)),
        PaletteColor("blue", 0x5, (0, 0, 255)),
        PaletteColor("green", 0x6, (0, 255, 0)),
    ),
)

# !!! PROVISIONAL !!! Not measured on this panel. Rough estimates of how Spectra 6
# pigments look under indoor light, of the same order as community-published Spectra 6
# calibrations (e.g. the "saturated" palette used for Pimoroni's Spectra 6 Inky).
# Replace after hardware calibration (photograph/colorimeter of solid swatches), or
# pass a JSON file via ``--measured-palette`` / ``palette.load_palette_json``.
MEASURED_PALETTE_IS_PROVISIONAL: Final = True
MEASURED_PALETTE: Final = Palette(
    "measured-provisional",
    (
        PaletteColor("black", 0x0, (25, 30, 33)),
        PaletteColor("white", 0x1, (180, 182, 180)),
        PaletteColor("yellow", 0x2, (208, 190, 71)),
        PaletteColor("red", 0x3, (156, 72, 75)),
        PaletteColor("blue", 0x5, (61, 59, 128)),
        PaletteColor("green", 0x6, (58, 91, 70)),
    ),
)

# --------------------------------------------------------------------------- raw format
RAW_MAGIC: Final = b"PC6F"
RAW_VERSION: Final = 1
RAW_BITS_PER_PIXEL: Final = 4
RAW_HEADER_STRUCT: Final = "<4sBBHHH"  # magic, version, bpp, width, height, reserved
RAW_HEADER_SIZE: Final = 12
RAW_PAD_COLOR: Final = "white"  # fills the low nibble of the last byte when width is odd

# --------------------------------------------------------------------------- quantisation
DEFAULT_BAYER_SIZE: Final = 8
DEFAULT_CHROMA_WEIGHT: Final = 2.0  # chosen by visual comparison of 1.0/2.0/3.0
DEFAULT_PIN_TOLERANCE: Final = 0  # max per-channel RGB deviation for "exact palette colour"
DEFAULT_BACKGROUND: Final = "white"
# Working space when the caller does not choose one (QuantizeOptions.color_space=None).
# Dithered modes mix colours, so a perceptual space is best. Undithered matching
# against the ideal palette is a *classification* of flat fills: plain RGB distance
# keeps light/pastel fills (e.g. a tab10 purple bar) on their hue, whereas Oklab
# (chroma-weighted or not) sends them, and mid greys, to white/red.
DEFAULT_DITHERED_SPACE: Final = ColorSpace.OKLAB
DEFAULT_UNDITHERED_SPACE: Final = ColorSpace.RGB

# --------------------------------------------------------------------------- collapse guard
# In undithered output, input colours covering at least this share of the image are
# checked for being merged into one panel colour (smaller ones are text/anti-aliasing).
COLLAPSE_MIN_SHARE: Final = 0.005
# Oklab distance above which two input colours count as visibly different.
COLLAPSE_MIN_DELTA: Final = 0.05

# --------------------------------------------------------------------------- text / cards
DEFAULT_FONT_PATH: Final = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
DEFAULT_BOLD_FONT_PATH: Final = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
CARD_MARGIN: Final = 24
CARD_TITLE_SIZE: Final = 40
CARD_BODY_SIZE: Final = 24
CARD_LINE_SPACING: Final = 6
CARD_ACCENT_BAR_HEIGHT: Final = 12
CARD_TITLE_GAP: Final = 16
CARD_ELLIPSIS: Final = "..."

# --------------------------------------------------------------------------- contact sheet
COMPARE_LABEL_HEIGHT: Final = 28
COMPARE_LABEL_SIZE: Final = 18
COMPARE_COLUMNS: Final = 4
