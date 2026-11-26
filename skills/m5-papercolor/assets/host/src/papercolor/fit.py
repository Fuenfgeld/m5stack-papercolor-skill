"""Fitting arbitrary images into the panel frame."""

from __future__ import annotations

from enum import StrEnum

from PIL import Image, ImageOps

from papercolor.config import Orientation
from papercolor.palette import RGB

_RESAMPLE = Image.Resampling.LANCZOS


class FitMode(StrEnum):
    CONTAIN = "contain"  # whole image visible, letterboxed with a background colour
    COVER = "cover"  # fill the frame, crop the overflow (centred)
    STRETCH = "stretch"  # fill the frame, ignore aspect ratio


def choose_orientation(size: tuple[int, int], requested: Orientation | None) -> Orientation:
    """Use the requested orientation, or pick landscape for wider-than-tall images."""
    if requested is not None:
        return requested
    width, height = size
    return Orientation.LANDSCAPE if width > height else Orientation.PORTRAIT


def flatten_alpha(img: Image.Image, background: RGB) -> Image.Image:
    """Return an RGB image, compositing any transparency onto ``background``."""
    if img.mode in ("RGBA", "LA", "PA") or "transparency" in img.info:
        rgba = img.convert("RGBA")
        base = Image.new("RGBA", rgba.size, (*background, 255))
        return Image.alpha_composite(base, rgba).convert("RGB")
    return img.convert("RGB")


def fit_image(
    img: Image.Image, size: tuple[int, int], mode: FitMode, background: RGB
) -> Image.Image:
    """Resize ``img`` (RGB) to exactly ``size`` using the chosen fit mode."""
    if mode is FitMode.STRETCH:
        return img.resize(size, _RESAMPLE)
    if mode is FitMode.COVER:
        return ImageOps.fit(img, size, method=_RESAMPLE)
    contained = ImageOps.contain(img, size, method=_RESAMPLE)
    canvas = Image.new("RGB", size, background)
    offset = ((size[0] - contained.width) // 2, (size[1] - contained.height) // 2)
    canvas.paste(contained, offset)
    return canvas
