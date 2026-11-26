from __future__ import annotations

import logging
from pathlib import Path

import numpy as np
import pytest
from PIL import Image

from papercolor import config
from papercolor.colorspace import ColorSpace
from papercolor.config import Orientation
from papercolor.fit import FitMode
from papercolor.pipeline import (
    ConvertOptions,
    PanelImage,
    convert_image,
    to_native,
    write_outputs,
)
from papercolor.quantize import DitherMode, QuantizeOptions
from papercolor.rawformat import codes_to_indices, decode_raw
from papercolor.render import indices_to_image, indices_to_rgb

IDEAL = config.IDEAL_PALETTE
MEASURED = config.MEASURED_PALETTE


def test_indices_to_rgb_and_image() -> None:
    idx = np.array([[0, 3]], dtype=np.uint8)
    rgb = indices_to_rgb(idx, IDEAL)
    assert rgb.tolist() == [[[0, 0, 0], [255, 0, 0]]]
    img = indices_to_image(idx, IDEAL)
    assert img.mode == "P"
    assert img.convert("RGB").getpixel((1, 0)) == (255, 0, 0)


def test_convert_auto_orientation(gradient_image: Image.Image) -> None:
    result = convert_image(gradient_image, ConvertOptions())
    assert result.orientation is Orientation.LANDSCAPE
    assert result.indices.shape == (400, 600)


def test_convert_explicit_portrait_cover(gradient_image: Image.Image) -> None:
    opts = ConvertOptions(
        orientation=Orientation.PORTRAIT,
        fit=FitMode.COVER,
        quantize=QuantizeOptions(dither=DitherMode.BAYER),
    )
    result = convert_image(gradient_image, opts)
    assert result.indices.shape == (600, 400)
    assert result.indices.max() < 6


def test_contain_background_is_exact_palette_colour(gradient_image: Image.Image) -> None:
    opts = ConvertOptions(orientation=Orientation.PORTRAIT, background="yellow")
    result = convert_image(gradient_image, opts)
    assert result.indices[0, 0] == IDEAL.index_of("yellow")


def test_convert_rejects_unknown_background(gradient_image: Image.Image) -> None:
    with pytest.raises(KeyError):
        convert_image(gradient_image, ConvertOptions(background="purple"))


def test_to_native_rotates_landscape() -> None:
    idx = np.zeros((400, 600), dtype=np.uint8)
    idx[0, 0] = 3
    native = to_native(PanelImage(idx, Orientation.LANDSCAPE))
    assert native.shape == (600, 400)
    # clockwise rotation: top-left of landscape becomes top-right of portrait
    assert native[0, 399] == 3
    portrait = np.zeros((600, 400), dtype=np.uint8)
    assert to_native(PanelImage(portrait, Orientation.PORTRAIT)) is portrait


def test_panel_image_validates_shape() -> None:
    with pytest.raises(ValueError, match="shape"):
        PanelImage(np.zeros((10, 10), dtype=np.uint8), Orientation.PORTRAIT)


def test_write_outputs(tmp_path: Path, gradient_image: Image.Image) -> None:
    result = convert_image(gradient_image, ConvertOptions())
    paths = write_outputs(result, tmp_path / "sub" / "img", IDEAL, MEASURED)
    assert paths.png.name == "img.png"
    assert paths.raw.name == "img.bin"
    assert paths.preview.name == "img.preview.png"
    png = Image.open(paths.png)
    assert png.size == (600, 400)
    colours = {c for _, c in png.convert("RGB").getcolors(maxcolors=1000) or []}
    assert colours <= {c.rgb for c in IDEAL.colors}
    preview_colours = {c for _, c in Image.open(paths.preview).convert("RGB").getcolors(1000) or []}
    assert preview_colours <= {c.rgb for c in MEASURED.colors}
    frame = decode_raw(paths.raw.read_bytes())
    assert (frame.width, frame.height) == (400, 600)  # stored in native orientation
    np.testing.assert_array_equal(codes_to_indices(frame.codes, IDEAL), to_native(result))


def test_convert_without_dither_reports_collapses(
    chart_image: Image.Image, caplog: pytest.LogCaptureFixture
) -> None:
    opts = ConvertOptions(
        quantize=QuantizeOptions(dither=DitherMode.NONE, color_space=ColorSpace.OKLAB)
    )
    with caplog.at_level(logging.WARNING, logger="papercolor"):
        result = convert_image(chart_image, opts)
    assert any(c.palette_color == "white" for c in result.collapses)
    assert "#9467bd" in caplog.text


def test_convert_with_dither_skips_collapse_check(chart_image: Image.Image) -> None:
    opts = ConvertOptions(quantize=QuantizeOptions(dither=DitherMode.BAYER))
    assert convert_image(chart_image, opts).collapses == ()


def test_landscape_top_edge_ends_up_on_native_right_edge() -> None:
    """Hardware-confirmed: landscape reads upright with the USB port on the RIGHT.

    The native frame is portrait with USB at the bottom; rotating the landscape
    content 90 deg clockwise puts its top row in the native right-most column, so
    turning the device a quarter turn counter-clockwise (USB to the right) shows it
    upright.
    """
    idx = np.zeros((400, 600), dtype=np.uint8)
    idx[:, 0] = 2  # landscape left column
    idx[0, :] = 3  # landscape top row (wins the shared corner)
    native = to_native(PanelImage(idx, Orientation.LANDSCAPE))
    assert np.all(native[:, 399] == 3)  # top row -> right column, read top to bottom
    assert np.all(native[0, :399] == 2)  # left column -> top row (away from USB)
