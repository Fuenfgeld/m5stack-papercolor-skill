"""Colour-space conversions. All functions take float arrays shaped (..., 3).

sRGB inputs/outputs are gamma-encoded values in [0, 1].
"""

from __future__ import annotations

from enum import StrEnum

import numpy as np
from numpy.typing import NDArray

FloatArray = NDArray[np.float64]


class ColorSpace(StrEnum):
    RGB = "rgb"  # plain gamma-encoded sRGB, for comparison
    OKLAB = "oklab"
    CIELAB = "cielab"


_SRGB_THRESHOLD = 0.04045
_LINEAR_THRESHOLD = 0.0031308

_LINEAR_TO_LMS = np.array(
    [
        [0.4122214708, 0.5363325363, 0.0514459929],
        [0.2119034982, 0.6806995451, 0.1073969566],
        [0.0883024619, 0.2817188376, 0.6299787005],
    ]
)
_LMS_TO_OKLAB = np.array(
    [
        [0.2104542553, 0.7936177850, -0.0040720468],
        [1.9779984951, -2.4285922050, 0.4505937099],
        [0.0259040371, 0.7827717662, -0.8086757660],
    ]
)
_LINEAR_TO_XYZ = np.array(
    [
        [0.4124564, 0.3575761, 0.1804375],
        [0.2126729, 0.7151522, 0.0721750],
        [0.0193339, 0.1191920, 0.9503041],
    ]
)
_D65_WHITE = np.array([0.95047, 1.0, 1.08883])
_LAB_EPSILON = 216 / 24389
_LAB_KAPPA = 24389 / 27


def srgb_to_linear(srgb: FloatArray) -> FloatArray:
    a = np.asarray(srgb, dtype=np.float64)
    return np.where(a <= _SRGB_THRESHOLD, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(linear: FloatArray) -> FloatArray:
    a = np.clip(np.asarray(linear, dtype=np.float64), 0.0, None)
    return np.where(a <= _LINEAR_THRESHOLD, a * 12.92, 1.055 * a ** (1 / 2.4) - 0.055)


def srgb_to_oklab(srgb: FloatArray) -> FloatArray:
    lms = srgb_to_linear(srgb) @ _LINEAR_TO_LMS.T
    lab: FloatArray = np.cbrt(lms) @ _LMS_TO_OKLAB.T
    return lab


def oklab_to_srgb(lab: FloatArray) -> FloatArray:
    lms = (np.asarray(lab, dtype=np.float64) @ np.linalg.inv(_LMS_TO_OKLAB).T) ** 3
    return linear_to_srgb(lms @ np.linalg.inv(_LINEAR_TO_LMS).T)


def srgb_to_cielab(srgb: FloatArray) -> FloatArray:
    xyz = (srgb_to_linear(srgb) @ _LINEAR_TO_XYZ.T) / _D65_WHITE
    f = np.where(xyz > _LAB_EPSILON, np.cbrt(xyz), (_LAB_KAPPA * xyz + 16) / 116)
    lightness = 116 * f[..., 1] - 16
    a = 500 * (f[..., 0] - f[..., 1])
    b = 200 * (f[..., 1] - f[..., 2])
    return np.stack([lightness, a, b], axis=-1)


def to_space(srgb: FloatArray, space: ColorSpace) -> FloatArray:
    """Convert gamma-encoded sRGB in [0, 1] to the given working space."""
    if space is ColorSpace.OKLAB:
        return srgb_to_oklab(srgb)
    if space is ColorSpace.CIELAB:
        return srgb_to_cielab(srgb)
    return np.asarray(srgb, dtype=np.float64)


def compress_lightness(srgb: FloatArray, black: FloatArray, white: FloatArray) -> FloatArray:
    """Linearly remap Oklab lightness [0, 1] onto the [black, white] lightness range.

    The panel cannot show anything darker than its black or lighter than its white,
    so squeezing the tonal range first keeps error diffusion from piling up error
    in highlights/shadows. Hue and chroma are left unchanged.
    """
    lab = srgb_to_oklab(srgb)
    l_black = float(srgb_to_oklab(black)[0])
    l_white = float(srgb_to_oklab(white)[0])
    scaled = lab.copy()
    scaled[..., 0] = l_black + lab[..., 0] * (l_white - l_black)
    return np.clip(oklab_to_srgb(scaled), 0.0, 1.0)
