"""High-level conversion: image in, panel-ready indices and output files out."""

from __future__ import annotations

import logging
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from numpy.typing import NDArray
from PIL import Image

from papercolor import config
from papercolor.collapse import Collapse, find_collapses
from papercolor.config import Orientation, panel_size
from papercolor.fit import FitMode, choose_orientation, fit_image, flatten_alpha
from papercolor.palette import Palette
from papercolor.quantize import DitherMode, QuantizeOptions, quantize
from papercolor.rawformat import encode_raw
from papercolor.render import indices_to_image

logger = logging.getLogger(__name__)


@dataclass(frozen=True)
class PanelImage:
    """Palette indices sized for the panel in the given orientation.

    ``collapses`` lists visibly different input colours that undithered quantisation
    merged into one panel colour (always empty for dithered or synthetic images).
    """

    indices: NDArray[np.uint8]
    orientation: Orientation
    collapses: tuple[Collapse, ...] = ()

    def __post_init__(self) -> None:
        width, height = panel_size(self.orientation)
        if self.indices.shape != (height, width):
            raise ValueError(
                f"index array shape {self.indices.shape} does not match {self.orientation}"
            )


@dataclass(frozen=True)
class ConvertOptions:
    orientation: Orientation | None = None  # None = auto from aspect ratio
    fit: FitMode = FitMode.CONTAIN
    background: str = config.DEFAULT_BACKGROUND  # palette colour name
    quantize: QuantizeOptions = field(default_factory=QuantizeOptions)
    ideal: Palette = config.IDEAL_PALETTE
    measured: Palette = config.MEASURED_PALETTE


@dataclass(frozen=True)
class OutputPaths:
    png: Path
    raw: Path
    preview: Path


def prepare_image(img: Image.Image, options: ConvertOptions) -> tuple[Image.Image, Orientation]:
    """Flatten alpha and fit into the panel frame; returns the RGB image and orientation."""
    background = options.ideal.color(options.background).rgb
    orientation = choose_orientation(img.size, options.orientation)
    fitted = fit_image(
        flatten_alpha(img, background), panel_size(orientation), options.fit, background
    )
    return fitted, orientation


def convert_image(img: Image.Image, options: ConvertOptions) -> PanelImage:
    """Fit and quantise an arbitrary image for the panel."""
    fitted, orientation = prepare_image(img, options)
    rgb = np.asarray(fitted, dtype=np.uint8)
    indices = quantize(rgb, options.measured, options.quantize, options.ideal)
    collapses: tuple[Collapse, ...] = ()
    if options.quantize.dither is DitherMode.NONE:
        collapses = find_collapses(rgb, indices, options.ideal)
        for collapse in collapses:
            logger.warning("colour collapse: %s", collapse.message())
    return PanelImage(indices, orientation, collapses)


def to_native(image: PanelImage) -> NDArray[np.uint8]:
    """Indices in the native portrait frame that the raw format stores.

    Hardware-confirmed: the native frame is upright with the USB port at the BOTTOM.
    Landscape content is rotated 90 deg clockwise (its top row becomes the native
    right-most column), so it reads upright with the USB port on the RIGHT.
    """
    if image.orientation is Orientation.PORTRAIT:
        return image.indices
    return np.ascontiguousarray(np.rot90(image.indices, k=-1))


def write_outputs(image: PanelImage, stem: Path, ideal: Palette, measured: Palette) -> OutputPaths:
    """Write ``<stem>.png`` (ideal colours), ``<stem>.bin`` (raw) and ``<stem>.preview.png``."""
    stem.parent.mkdir(parents=True, exist_ok=True)
    paths = OutputPaths(
        png=stem.with_name(stem.name + ".png"),
        raw=stem.with_name(stem.name + ".bin"),
        preview=stem.with_name(stem.name + ".preview.png"),
    )
    indices_to_image(image.indices, ideal).save(paths.png, optimize=True)
    indices_to_image(image.indices, measured).save(paths.preview, optimize=True)
    paths.raw.write_bytes(encode_raw(to_native(image), ideal))
    logger.info("wrote %s, %s, %s", paths.png, paths.raw, paths.preview)
    return paths
