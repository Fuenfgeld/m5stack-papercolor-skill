from __future__ import annotations

import numpy as np
import pytest

from papercolor.colorspace import (
    ColorSpace,
    compress_lightness,
    linear_to_srgb,
    oklab_to_srgb,
    srgb_to_cielab,
    srgb_to_linear,
    srgb_to_oklab,
    to_space,
)


def test_linear_roundtrip() -> None:
    x = np.linspace(0, 1, 50)
    np.testing.assert_allclose(linear_to_srgb(srgb_to_linear(x)), x, atol=1e-9)


def test_oklab_white_and_black() -> None:
    lab = srgb_to_oklab(np.array([[1.0, 1.0, 1.0], [0.0, 0.0, 0.0]]))
    np.testing.assert_allclose(lab[0], [1.0, 0.0, 0.0], atol=1e-3)
    np.testing.assert_allclose(lab[1], [0.0, 0.0, 0.0], atol=1e-6)


def test_oklab_roundtrip() -> None:
    rng = np.random.default_rng(0)
    rgb = rng.random((100, 3))
    np.testing.assert_allclose(oklab_to_srgb(srgb_to_oklab(rgb)), rgb, atol=1e-6)


def test_cielab_reference_values() -> None:
    lab = srgb_to_cielab(np.array([[1.0, 1.0, 1.0], [1.0, 0.0, 0.0]]))
    np.testing.assert_allclose(lab[0], [100.0, 0.0, 0.0], atol=0.05)
    # sRGB red in CIELAB (D65) is approx L=53.24, a=80.09, b=67.20
    np.testing.assert_allclose(lab[1], [53.24, 80.09, 67.20], atol=0.1)


@pytest.mark.parametrize("space", list(ColorSpace))
def test_to_space_preserves_shape(space: ColorSpace) -> None:
    arr = np.zeros((4, 5, 3))
    assert to_space(arr, space).shape == (4, 5, 3)


def test_to_space_rgb_is_identity() -> None:
    arr = np.full((2, 2, 3), 0.25)
    np.testing.assert_array_equal(to_space(arr, ColorSpace.RGB), arr)


def test_compress_lightness_maps_extremes_to_palette_range() -> None:
    black = np.array([0.1, 0.1, 0.1])
    white = np.array([0.6, 0.6, 0.6])
    out = compress_lightness(np.array([[0.0, 0.0, 0.0], [1.0, 1.0, 1.0]]), black, white)
    lab_out = srgb_to_oklab(out)
    lab_ref = srgb_to_oklab(np.stack([black, white]))
    np.testing.assert_allclose(lab_out[:, 0], lab_ref[:, 0], atol=1e-6)
    assert np.all(out >= 0) and np.all(out <= 1)
