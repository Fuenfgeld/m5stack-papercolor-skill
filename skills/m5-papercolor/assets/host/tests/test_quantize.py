from __future__ import annotations

import numpy as np
import pytest
from conftest import CHART_BARS
from PIL import Image

from papercolor import config
from papercolor.colorspace import ColorSpace
from papercolor.quantize import (
    DitherMode,
    QuantizeOptions,
    bayer_matrix,
    nearest_indices,
    quantize,
)

IDEAL = config.IDEAL_PALETTE
MEASURED = config.MEASURED_PALETTE


def _rgb(img: Image.Image) -> np.ndarray:
    return np.asarray(img, dtype=np.uint8)


def test_bayer_matrix_is_permutation_of_levels() -> None:
    m = bayer_matrix(4)
    assert m.shape == (4, 4)
    np.testing.assert_allclose(np.sort(m.ravel()), (np.arange(16) + 0.5) / 16)


def test_bayer_matrix_rejects_non_power_of_two() -> None:
    with pytest.raises(ValueError):
        bayer_matrix(3)


def test_nearest_indices_simple() -> None:
    pal = np.array([[0.0, 0.0, 0.0], [1.0, 1.0, 1.0]])
    px = np.array([[0.1, 0.1, 0.1], [0.9, 0.8, 0.9]])
    np.testing.assert_array_equal(nearest_indices(px, pal), [0, 1])


@pytest.mark.parametrize("space", list(ColorSpace))
@pytest.mark.parametrize("dither", list(DitherMode))
def test_exact_palette_colours_survive_every_mode(
    flat_image: Image.Image, space: ColorSpace, dither: DitherMode
) -> None:
    """Flat areas in ideal palette colours must map to themselves (via measured palette)."""
    opts = QuantizeOptions(dither=dither, color_space=space)
    idx = quantize(_rgb(flat_image), MEASURED, opts)
    assert idx.shape == (20, 30)
    assert idx.dtype == np.uint8
    assert idx[5, 5] == IDEAL.index_of("red")
    assert idx[5, 15] == IDEAL.index_of("blue")
    assert idx[5, 25] == IDEAL.index_of("green")
    assert idx[15, 5] == IDEAL.index_of("black")
    assert idx[15, 15] == IDEAL.index_of("yellow")
    assert idx[15, 25] == IDEAL.index_of("white")


def test_without_dither_uniform_grey_is_single_colour() -> None:
    grey = np.full((16, 16, 3), 128, dtype=np.uint8)
    idx = quantize(grey, MEASURED, QuantizeOptions(dither=DitherMode.NONE))
    assert len(np.unique(idx)) == 1


@pytest.mark.parametrize(
    "dither",
    [DitherMode.FLOYD_STEINBERG, DitherMode.ATKINSON, DitherMode.JARVIS, DitherMode.BAYER],
)
def test_dither_mixes_black_and_white_for_grey(dither: DitherMode) -> None:
    grey = np.full((32, 32, 3), 128, dtype=np.uint8)
    idx = quantize(grey, IDEAL, QuantizeOptions(dither=dither, compress_range=False))
    used = set(np.unique(idx).tolist())
    assert {IDEAL.index_of("black"), IDEAL.index_of("white")} <= used


def test_floyd_steinberg_preserves_mean_lightness() -> None:
    level = 0.3
    grey = np.full((40, 40, 3), round(255 * level), dtype=np.uint8)
    opts = QuantizeOptions(
        dither=DitherMode.FLOYD_STEINBERG, color_space=ColorSpace.RGB, compress_range=False
    )
    idx = quantize(grey, IDEAL, opts)
    rendered_mean = float(IDEAL.rgb_array()[idx].mean()) / 255
    assert rendered_mean == pytest.approx(level, abs=0.03)


def test_serpentine_flag_changes_scan(gradient_image: Image.Image) -> None:
    arr = _rgb(gradient_image)
    a = quantize(arr, MEASURED, QuantizeOptions(dither=DitherMode.FLOYD_STEINBERG))
    b = quantize(
        arr, MEASURED, QuantizeOptions(dither=DitherMode.FLOYD_STEINBERG, serpentine=False)
    )
    assert a.shape == b.shape
    assert not np.array_equal(a, b)


def test_quantize_rejects_bad_shape() -> None:
    with pytest.raises(ValueError, match="H, W, 3"):
        quantize(np.zeros((4, 4), dtype=np.uint8), IDEAL, QuantizeOptions())


def test_perceptual_space_differs_from_rgb_on_gradient(gradient_image: Image.Image) -> None:
    arr = _rgb(gradient_image)
    rgb = quantize(arr, MEASURED, QuantizeOptions(color_space=ColorSpace.RGB))
    ok = quantize(arr, MEASURED, QuantizeOptions(color_space=ColorSpace.OKLAB))
    assert not np.array_equal(rgb, ok)


def test_chroma_weight_one_is_plain_distance_and_ignored_for_rgb(
    gradient_image: Image.Image,
) -> None:
    arr = _rgb(gradient_image)
    rgb_a = quantize(arr, MEASURED, QuantizeOptions(color_space=ColorSpace.RGB, chroma_weight=1.0))
    rgb_b = quantize(arr, MEASURED, QuantizeOptions(color_space=ColorSpace.RGB, chroma_weight=3.0))
    np.testing.assert_array_equal(rgb_a, rgb_b)


def test_higher_chroma_weight_keeps_grey_ramp_more_neutral() -> None:
    row = np.repeat(np.linspace(0, 255, 64)[None, :, None], 3, axis=2)
    ramp = np.repeat(row, 32, axis=0).astype(np.uint8)
    neutral = {MEASURED.index_of("black"), MEASURED.index_of("white")}

    def neutral_share(weight: float) -> float:
        opts = QuantizeOptions(dither=DitherMode.ATKINSON, chroma_weight=weight)
        idx = quantize(ramp, MEASURED, opts)
        return float(np.isin(idx, list(neutral)).mean())

    assert neutral_share(2.0) > neutral_share(1.0)


def test_no_dither_keeps_dark_grey_text_black() -> None:
    """Range compression must not lift dark greys onto the dull measured green."""
    dark = np.full((4, 4, 3), 40, dtype=np.uint8)
    idx = quantize(dark, MEASURED, QuantizeOptions(dither=DitherMode.NONE))
    assert np.all(idx == MEASURED.index_of("black"))


def test_undithered_matches_intent_against_ideal_palette() -> None:
    """A typical chart green must stay green even though measured green is dark."""
    chart_green = np.full((4, 4, 3), (44, 160, 44), dtype=np.uint8)
    idx = quantize(chart_green, MEASURED, QuantizeOptions(dither=DitherMode.NONE))
    assert np.all(idx == MEASURED.index_of("green"))
    measured = QuantizeOptions(dither=DitherMode.NONE, undithered_uses_ideal=False)
    assert not np.all(quantize(chart_green, MEASURED, measured) == MEASURED.index_of("green"))


def test_default_space_depends_on_dither_mode() -> None:
    """Undithered + ideal match defaults to RGB; everything else to Oklab."""
    assert QuantizeOptions(dither=DitherMode.NONE).working_space is ColorSpace.RGB
    for dither in DitherMode:
        if dither is not DitherMode.NONE:
            assert QuantizeOptions(dither=dither).working_space is ColorSpace.OKLAB
    measured = QuantizeOptions(dither=DitherMode.NONE, undithered_uses_ideal=False)
    assert measured.working_space is ColorSpace.OKLAB


@pytest.mark.parametrize("space", list(ColorSpace))
@pytest.mark.parametrize("dither", list(DitherMode))
def test_explicit_space_is_honoured(space: ColorSpace, dither: DitherMode) -> None:
    assert QuantizeOptions(dither=dither, color_space=space).working_space is space


@pytest.mark.parametrize(("bar", "expected"), [
    ("Mo", "blue"), ("Tu", "red"), ("We", "green"), ("Th", "red"), ("Fr", "blue"),
])  # fmt: skip
def test_undithered_default_keeps_every_chart_bar_coloured(bar: str, expected: str) -> None:
    """Regression: with Oklab the light purple Friday bar became white and vanished."""
    fill = np.full((4, 4, 3), CHART_BARS[bar], dtype=np.uint8)
    idx = quantize(fill, MEASURED, QuantizeOptions(dither=DitherMode.NONE))
    assert np.all(idx == IDEAL.index_of(expected))


def test_undithered_default_keeps_grey_outline_dark_and_light_grey_white() -> None:
    outline = np.full((2, 2, 3), 120, dtype=np.uint8)
    box = np.full((2, 2, 3), 230, dtype=np.uint8)
    opts = QuantizeOptions(dither=DitherMode.NONE)
    assert np.all(quantize(outline, MEASURED, opts) == IDEAL.index_of("black"))
    assert np.all(quantize(box, MEASURED, opts) == IDEAL.index_of("white"))


def test_explicit_oklab_without_dither_still_uses_oklab() -> None:
    purple = np.full((2, 2, 3), (148, 103, 189), dtype=np.uint8)
    opts = QuantizeOptions(dither=DitherMode.NONE, color_space=ColorSpace.OKLAB)
    assert np.all(quantize(purple, MEASURED, opts) == IDEAL.index_of("white"))
