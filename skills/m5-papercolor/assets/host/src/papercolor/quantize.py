"""Quantisation of RGB images to palette indices, with optional dithering.

Colour *matching* happens against a "match" palette (normally the measured panel
colours) in a selectable working space; the returned indices are positions in the
palette, which are identical for the ideal and measured palettes, so output is
emitted with the ideal palette / device codes.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass
from enum import StrEnum

import numpy as np
from numpy.typing import NDArray

from papercolor import config
from papercolor.colorspace import (
    ColorSpace,
    FloatArray,
    compress_lightness,
    srgb_to_oklab,
    to_space,
)
from papercolor.palette import Palette, check_compatible

logger = logging.getLogger(__name__)

IndexArray = NDArray[np.uint8]
_CHANNEL_MAX = 255.0


class DitherMode(StrEnum):
    NONE = "none"
    FLOYD_STEINBERG = "floyd-steinberg"
    ATKINSON = "atkinson"
    JARVIS = "jarvis"
    BAYER = "bayer"


@dataclass(frozen=True)
class DiffusionKernel:
    """Error-diffusion weights as (dx, dy, weight); weights need not sum to 1."""

    taps: tuple[tuple[int, int, float], ...]

    @property
    def reach(self) -> int:
        return max(max(abs(dx), dy) for dx, dy, _ in self.taps)


def _kernel(divisor: float, taps: tuple[tuple[int, int, int], ...]) -> DiffusionKernel:
    return DiffusionKernel(tuple((dx, dy, w / divisor) for dx, dy, w in taps))


KERNELS: dict[DitherMode, DiffusionKernel] = {
    DitherMode.FLOYD_STEINBERG: _kernel(16, ((1, 0, 7), (-1, 1, 3), (0, 1, 5), (1, 1, 1))),
    # Atkinson diffuses only 6/8 of the error: lighter, higher-contrast, less smear.
    DitherMode.ATKINSON: _kernel(
        8, ((1, 0, 1), (2, 0, 1), (-1, 1, 1), (0, 1, 1), (1, 1, 1), (0, 2, 1))
    ),
    DitherMode.JARVIS: _kernel(
        48,
        (
            (1, 0, 7), (2, 0, 5),
            (-2, 1, 3), (-1, 1, 5), (0, 1, 7), (1, 1, 5), (2, 1, 3),
            (-2, 2, 1), (-1, 2, 3), (0, 2, 5), (1, 2, 3), (2, 2, 1),
        ),
    ),
}  # fmt: skip


@dataclass(frozen=True)
class QuantizeOptions:
    dither: DitherMode = DitherMode.NONE
    # None = automatic, see ``working_space``. An explicit value is always honoured.
    color_space: ColorSpace | None = None
    serpentine: bool = True
    bayer_size: int = config.DEFAULT_BAYER_SIZE
    # Squeeze input lightness into the panel's black..white range before *dithering*
    # (ignored for DitherMode.NONE, where it would push dark greys onto dull colours).
    compress_range: bool = True
    pin_tolerance: int | None = config.DEFAULT_PIN_TOLERANCE  # None disables pinning
    # Scales the chroma axes (a, b) of Lab spaces before matching. > 1 makes neutral
    # greys prefer black/white mixes over the dull, dark measured red/green.
    chroma_weight: float = config.DEFAULT_CHROMA_WEIGHT
    # Without dithering nothing is mixed, so the job is to classify the *intended*
    # colour: match against the ideal palette (a chart green stays green even though
    # the measured green is dark enough that yellow would be nearer).
    undithered_uses_ideal: bool = True

    @property
    def working_space(self) -> ColorSpace:
        """The colour space actually used for matching.

        Explicit ``color_space`` wins. Otherwise undithered matching against the ideal
        palette uses RGB (keeps distinct flat fills, see ``config``); every other
        combination uses Oklab.
        """
        if self.color_space is not None:
            return self.color_space
        if self.dither is DitherMode.NONE and self.undithered_uses_ideal:
            return config.DEFAULT_UNDITHERED_SPACE
        return config.DEFAULT_DITHERED_SPACE


def bayer_matrix(size: int) -> FloatArray:
    """Normalised Bayer threshold matrix with values (k + 0.5) / size**2."""
    if size < 2 or size & (size - 1):
        raise ValueError(f"Bayer size must be a power of two >= 2, got {size}")
    m = np.zeros((1, 1), dtype=np.int64)
    while m.shape[0] < size:
        m = np.block([[4 * m, 4 * m + 2], [4 * m + 3, 4 * m + 1]])
    return (m + 0.5) / (size * size)


def nearest_indices(pixels: FloatArray, palette: FloatArray) -> NDArray[np.intp]:
    """Index of the nearest palette entry (squared Euclidean) for each pixel (..., 3)."""
    d = ((pixels[..., None, :] - palette) ** 2).sum(axis=-1)
    return np.argmin(d, axis=-1)


def pinned_indices(rgb: IndexArray, palette: Palette, tolerance: int | None) -> NDArray[np.int16]:
    """Palette index for pixels already (within tolerance) equal to a palette colour, else -1."""
    out = np.full(rgb.shape[:2], -1, dtype=np.int16)
    if tolerance is None:
        return out
    signed = rgb.astype(np.int16)
    for idx, colour in enumerate(palette.colors):
        diff = np.abs(signed - np.array(colour.rgb, dtype=np.int16)).max(axis=-1)
        out[(diff <= tolerance) & (out < 0)] = idx
    return out


def quantize(
    rgb: IndexArray,
    match_palette: Palette,
    options: QuantizeOptions,
    output_palette: Palette = config.IDEAL_PALETTE,
) -> IndexArray:
    """Quantise an (H, W, 3) uint8 sRGB image to (H, W) palette indices.

    Pixels that already equal an ``output_palette`` colour (within ``pin_tolerance``)
    are pinned to it and neither receive nor spread dithering error, so flat UI
    elements stay solid even next to dithered photos.
    """
    if rgb.ndim != 3 or rgb.shape[2] != 3:
        raise ValueError(f"expected an (H, W, 3) array, got shape {rgb.shape}")
    check_compatible(match_palette, output_palette)
    pinned = pinned_indices(rgb, output_palette, options.pin_tolerance)
    srgb = rgb.astype(np.float64) / _CHANNEL_MAX
    undithered = options.dither is DitherMode.NONE
    reference = output_palette if undithered and options.undithered_uses_ideal else match_palette
    pal_srgb = reference.rgb_array().astype(np.float64) / _CHANNEL_MAX
    if options.compress_range and not undithered:
        srgb = _compress_to_palette(srgb, pal_srgb)
    space = options.working_space
    work = _weighted(to_space(srgb, space), space, options.chroma_weight)
    pal_work = _weighted(to_space(pal_srgb, space), space, options.chroma_weight)
    logger.debug("quantize %s in %s", options.dither, space)
    if options.dither is DitherMode.NONE:
        idx = nearest_indices(work, pal_work)
    elif options.dither is DitherMode.BAYER:
        idx = _ordered(work, pal_work, bayer_matrix(options.bayer_size), srgb_to_oklab(pal_srgb))
    else:
        idx = _error_diffuse(work, pal_work, KERNELS[options.dither], options.serpentine, pinned)
    return np.where(pinned >= 0, pinned, idx).astype(np.uint8)


def _weighted(values: FloatArray, space: ColorSpace, chroma_weight: float) -> FloatArray:
    if space is ColorSpace.RGB or chroma_weight == 1.0:
        return values
    weighted: FloatArray = values * np.array([1.0, chroma_weight, chroma_weight])
    return weighted


def _compress_to_palette(srgb: FloatArray, pal_srgb: FloatArray) -> FloatArray:
    lightness = srgb_to_oklab(pal_srgb)[:, 0]
    return compress_lightness(
        srgb, pal_srgb[int(np.argmin(lightness))], pal_srgb[int(np.argmax(lightness))]
    )


def _ordered(
    work: FloatArray, pal_work: FloatArray, thresholds: FloatArray, pal_oklab: FloatArray
) -> NDArray[np.intp]:
    """Knoll-style pattern dithering, vectorised over the whole image.

    For every pixel a "mixing plan" of n*n palette entries is built whose mean
    approximates the pixel colour; the plan is sorted by lightness and the Bayer
    threshold at (x, y) picks the entry. Works for arbitrary multi-colour palettes.
    """
    h, w, _ = work.shape
    levels = thresholds.size
    lo, hi = pal_work.min(axis=0), pal_work.max(axis=0)
    plan = np.empty((h, w, levels), dtype=np.intp)
    error = np.zeros_like(work)
    for i in range(levels):
        choice = nearest_indices(np.clip(work + error, lo, hi), pal_work)
        plan[..., i] = choice
        error += work - pal_work[choice]
    plan.sort(axis=-1)  # sort by index first so ties are deterministic
    order = np.argsort(pal_oklab[:, 0][plan], axis=-1, kind="stable")
    plan = np.take_along_axis(plan, order, axis=-1)
    n = thresholds.shape[0]
    rank = np.tile((thresholds * levels).astype(np.intp), (h // n + 1, w // n + 1))[:h, :w]
    return np.take_along_axis(plan, rank[..., None], axis=-1)[..., 0]


def _error_diffuse(
    work: FloatArray,
    pal_work: FloatArray,
    kernel: DiffusionKernel,
    serpentine: bool,
    pinned: NDArray[np.int16],
) -> NDArray[np.intp]:
    """Generic error diffusion in pure Python (fast enough for 400x600 in a few seconds).

    Uses a padded flat buffer per channel so the inner loop needs no bounds checks.
    Values are clamped to the palette's bounding box before matching, which stops
    error from running away on out-of-gamut input.
    """
    h, w, _ = work.shape
    pad = kernel.reach
    stride = w + 2 * pad
    padded = np.zeros((h + pad, stride, 3))
    padded[:h, pad : pad + w] = work
    chans = [padded[..., c].ravel().tolist() for c in range(3)]
    palette = [tuple(float(v) for v in row) for row in pal_work]
    lo = [float(v) for v in pal_work.min(axis=0)]
    hi = [float(v) for v in pal_work.max(axis=0)]
    fwd = [(dy * stride + dx, wt) for dx, dy, wt in kernel.taps]
    rev = [(dy * stride - dx, wt) for dx, dy, wt in kernel.taps]
    pins = pinned.tolist()
    out = np.empty((h, w), dtype=np.intp)
    for y in range(h):
        reverse = serpentine and y % 2 == 1
        row = _diffuse_row(
            chans, palette, lo=lo, hi=hi, taps=rev if reverse else fwd,
            base=y * stride + pad, width=w, reverse=reverse, pins=pins[y],
        )  # fmt: skip
        out[y] = row
    return out


def _diffuse_row(
    chans: list[list[float]],
    palette: list[tuple[float, ...]],
    *,
    lo: list[float],
    hi: list[float],
    taps: list[tuple[int, float]],
    base: int,
    width: int,
    reverse: bool,
    pins: list[int],
) -> list[int]:
    c0, c1, c2 = chans
    row = [0] * width
    xs = range(width - 1, -1, -1) if reverse else range(width)
    for x in xs:
        if pins[x] >= 0:  # pinned pixels absorb incoming error and spread none
            row[x] = pins[x]
            continue
        i = base + x
        v0 = min(max(c0[i], lo[0]), hi[0])
        v1 = min(max(c1[i], lo[1]), hi[1])
        v2 = min(max(c2[i], lo[2]), hi[2])
        best, best_d = 0, float("inf")
        for k, (p0, p1, p2) in enumerate(palette):
            d = (v0 - p0) ** 2 + (v1 - p1) ** 2 + (v2 - p2) ** 2
            if d < best_d:
                best, best_d = k, d
        row[x] = best
        p0, p1, p2 = palette[best]
        e0, e1, e2 = v0 - p0, v1 - p1, v2 - p2
        for off, wt in taps:
            j = i + off
            c0[j] += e0 * wt
            c1[j] += e1 * wt
            c2[j] += e2 * wt
    return row
