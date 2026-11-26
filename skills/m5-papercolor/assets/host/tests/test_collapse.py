"""Guard that reports visibly different input colours merged into one panel colour."""

from __future__ import annotations

import numpy as np
import pytest
from conftest import CHART_BARS
from numpy.typing import NDArray
from PIL import Image

from papercolor import config
from papercolor.collapse import Collapse, ColourShare, find_collapses
from papercolor.colorspace import ColorSpace
from papercolor.quantize import DitherMode, QuantizeOptions, quantize

IDEAL = config.IDEAL_PALETTE
MEASURED = config.MEASURED_PALETTE


def _collapses(img: Image.Image, space: ColorSpace | None = None) -> tuple[Collapse, ...]:
    rgb: NDArray[np.uint8] = np.asarray(img, dtype=np.uint8)
    idx = quantize(rgb, MEASURED, QuantizeOptions(dither=DitherMode.NONE, color_space=space))
    return find_collapses(rgb, idx, IDEAL)


def _hexes(c: Collapse) -> set[str]:
    return {s.hex for s in c.inputs}


def test_oklab_reports_purple_bar_vanishing_into_background(chart_image: Image.Image) -> None:
    found = _collapses(chart_image, ColorSpace.OKLAB)
    white = [c for c in found if c.palette_color == "white"]
    assert len(white) == 1
    background = white[0].background
    assert background is not None
    assert background == ColourShare((255, 255, 255), background.share)
    assert "#9467bd" in _hexes(white[0])
    msg = white[0].message()
    assert "#9467bd" in msg
    assert "white" in msg
    assert "vanish" in msg


def test_default_rgb_has_no_vanishing_bar_but_reports_shared_colours(
    chart_image: Image.Image,
) -> None:
    found = {c.palette_color: c for c in _collapses(chart_image)}
    assert "white" not in found  # nothing merges into the background any more
    assert _hexes(found["blue"]) == {"#1f77b4", "#9467bd"}
    assert _hexes(found["red"]) == {"#ff7f0e", "#d62728"}
    assert found["blue"].background is None
    msg = found["red"].message()
    assert "red" in msg
    assert "#ff7f0e" in msg
    assert "distinguish" in msg
    # largest share first
    assert found["blue"].inputs[0].rgb == CHART_BARS["Mo"]


def test_exact_palette_colours_do_not_collapse(flat_image: Image.Image) -> None:
    assert _collapses(flat_image) == ()


def test_small_regions_are_ignored() -> None:
    """Anti-aliased or tiny text pixels below the share threshold are not reported."""
    img = Image.new("RGB", (100, 100), (255, 255, 255))
    img.paste((240, 240, 240), (0, 0, 2, 2))  # 0.04 % of the image
    assert _collapses(img) == ()


def test_near_identical_shades_are_not_reported() -> None:
    img = Image.new("RGB", (100, 100), (255, 255, 255))
    img.paste((252, 252, 252), (0, 0, 50, 100))
    assert _collapses(img) == ()


def test_light_grey_fill_into_background_is_reported() -> None:
    img = Image.new("RGB", (100, 100), (255, 255, 255))
    img.paste((230, 230, 230), (0, 0, 30, 30))
    (found,) = _collapses(img)
    assert found.palette_color == "white"
    assert found.background is not None
    assert [s.hex for s in found.inputs] == ["#e6e6e6"]
    assert found.inputs[0].share == pytest.approx(0.09)


def test_find_collapses_validates_shapes() -> None:
    rgb = np.zeros((4, 4, 3), dtype=np.uint8)
    idx = np.zeros((4, 5), dtype=np.uint8)
    with pytest.raises(ValueError, match="shape"):
        find_collapses(rgb, idx, IDEAL)
