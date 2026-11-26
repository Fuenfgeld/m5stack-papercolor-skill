"""Contact sheet: one input rendered through several quantisation modes side by side."""

from __future__ import annotations

import logging
from dataclasses import replace
from typing import Final

from PIL import Image, ImageDraw, ImageFont

from papercolor import config
from papercolor.colorspace import ColorSpace
from papercolor.palette import Palette
from papercolor.pipeline import ConvertOptions, convert_image, prepare_image
from papercolor.quantize import DitherMode, QuantizeOptions
from papercolor.render import indices_to_image

logger = logging.getLogger(__name__)

CompareMode = tuple[str, QuantizeOptions]

DEFAULT_COMPARE_MODES: Final[tuple[CompareMode, ...]] = (
    ("none / rgb (default)", QuantizeOptions(DitherMode.NONE, ColorSpace.RGB)),
    ("none / oklab", QuantizeOptions(DitherMode.NONE, ColorSpace.OKLAB)),
    (
        "none / oklab, measured match",
        QuantizeOptions(DitherMode.NONE, ColorSpace.OKLAB, undithered_uses_ideal=False),
    ),
    ("floyd-steinberg / rgb", QuantizeOptions(DitherMode.FLOYD_STEINBERG, ColorSpace.RGB)),
    ("floyd-steinberg / oklab", QuantizeOptions(DitherMode.FLOYD_STEINBERG, ColorSpace.OKLAB)),
    ("floyd-steinberg / cielab", QuantizeOptions(DitherMode.FLOYD_STEINBERG, ColorSpace.CIELAB)),
    ("atkinson / oklab", QuantizeOptions(DitherMode.ATKINSON, ColorSpace.OKLAB)),
    ("jarvis / oklab", QuantizeOptions(DitherMode.JARVIS, ColorSpace.OKLAB)),
    ("bayer 8x8 / oklab", QuantizeOptions(DitherMode.BAYER, ColorSpace.OKLAB)),
)


def _labelled(tile: Image.Image, label: str, font: ImageFont.FreeTypeFont) -> Image.Image:
    out = Image.new("RGB", (tile.width, tile.height + config.COMPARE_LABEL_HEIGHT), "white")
    out.paste(tile.convert("RGB"), (0, config.COMPARE_LABEL_HEIGHT))
    ImageDraw.Draw(out).text((6, 4), label, font=font, fill="black")
    return out


def contact_sheet(
    img: Image.Image,
    options: ConvertOptions,
    modes: tuple[CompareMode, ...] = DEFAULT_COMPARE_MODES,
    display_palette: Palette | None = None,
    columns: int = config.COMPARE_COLUMNS,
) -> Image.Image:
    """Render ``img`` through every mode; tiles show ``display_palette`` (default measured)."""
    palette = display_palette or options.measured
    font = ImageFont.truetype(config.DEFAULT_FONT_PATH, config.COMPARE_LABEL_SIZE)
    fitted, _ = prepare_image(img, options)
    tiles = [_labelled(fitted, "original (fitted)", font)]
    for label, qopts in modes:
        logger.info("compare: %s", label)
        result = convert_image(img, replace(options, quantize=qopts))
        tiles.append(_labelled(indices_to_image(result.indices, palette), label, font))
    rows = -(-len(tiles) // columns)
    tw, th = tiles[0].size
    sheet = Image.new("RGB", (columns * tw, rows * th), "white")
    for i, tile in enumerate(tiles):
        sheet.paste(tile, ((i % columns) * tw, (i // columns) * th))
    return sheet
