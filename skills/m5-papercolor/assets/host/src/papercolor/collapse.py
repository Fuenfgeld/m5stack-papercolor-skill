"""Guard for undithered output: detect visibly different input colours that collapse.

Without dithering every input colour becomes exactly one of six panel colours. A
light-orange bar may become white (and vanish into the background) or two series
colours may become the same red. This module reports such merges cheaply so callers
(including agents that never see the panel) can notice them from logs/CLI output.

Heuristic: only colours covering at least ``min_share`` of the image are considered
(drops anti-aliasing and thin text). Within each output palette colour, those input
colours are grouped greedily (largest first) into clusters of Oklab radius
``min_delta``; more than one cluster means visibly different inputs were merged.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from numpy.typing import NDArray

from papercolor import config
from papercolor.colorspace import srgb_to_oklab
from papercolor.palette import RGB, Palette

_SHIFT_R = 16
_SHIFT_G = 8
_BYTE = 0xFF


@dataclass(frozen=True)
class ColourShare:
    """An input colour and the fraction of image pixels it covers."""

    rgb: RGB
    share: float

    @property
    def hex(self) -> str:
        return "#{:02x}{:02x}{:02x}".format(*self.rgb)

    def describe(self) -> str:
        return f"{self.hex} ({self.share:.1%})"


@dataclass(frozen=True)
class Collapse:
    """Visibly different input colours that all became ``palette_color``.

    ``background`` is set when the most common input colour (the image background) is
    part of the merge: then each colour in ``inputs`` disappears into it. Otherwise
    ``inputs`` holds two or more colours that can no longer be told apart.
    """

    palette_color: str
    inputs: tuple[ColourShare, ...]
    background: ColourShare | None = None

    def message(self) -> str:
        colours = ", ".join(s.describe() for s in self.inputs)
        if self.background is not None:
            return (
                f"{colours} became {self.palette_color!r}, the same as the background "
                f"{self.background.hex}: these regions vanish on the panel"
            )
        return (
            f"{colours} all became {self.palette_color!r}: "
            "they can no longer be distinguished on the panel"
        )


def _dominant(rgb: NDArray[np.uint8], min_share: float) -> tuple[list[ColourShare], list[int]]:
    """Input colours with share >= min_share (largest first) and the flat pixel index
    of one occurrence of each; the first entry is always the most common colour."""
    flat = rgb.reshape(-1, 3).astype(np.uint32)
    keys = (flat[:, 0] << _SHIFT_R) | (flat[:, 1] << _SHIFT_G) | flat[:, 2]
    uniq, first, counts = np.unique(keys, return_index=True, return_counts=True)
    order = np.argsort(-counts, kind="stable")
    total = keys.size
    shares: list[ColourShare] = []
    where: list[int] = []
    for pos in order:
        share = float(counts[pos]) / total
        if shares and share < min_share:
            break
        k = int(uniq[pos])
        shares.append(ColourShare((k >> _SHIFT_R, (k >> _SHIFT_G) & _BYTE, k & _BYTE), share))
        where.append(int(first[pos]))
    return shares, where


def _clusters(colours: list[ColourShare], min_delta: float) -> list[ColourShare]:
    """Greedy clustering (input sorted by share); returns one representative per cluster
    carrying the summed share of its members."""
    reps: list[ColourShare] = []
    rep_lab: list[NDArray[np.float64]] = []
    for c in colours:
        lab = srgb_to_oklab(np.array(c.rgb, dtype=np.float64) / 255.0)
        for i, other in enumerate(rep_lab):
            if float(np.linalg.norm(lab - other)) <= min_delta:
                reps[i] = ColourShare(reps[i].rgb, reps[i].share + c.share)
                break
        else:
            reps.append(c)
            rep_lab.append(lab)
    return reps


def find_collapses(
    rgb: NDArray[np.uint8],
    indices: NDArray[np.uint8],
    palette: Palette,
    *,
    min_share: float = config.COLLAPSE_MIN_SHARE,
    min_delta: float = config.COLLAPSE_MIN_DELTA,
) -> tuple[Collapse, ...]:
    """Report dominant input colours of ``rgb`` merged by quantisation into ``indices``."""
    if rgb.ndim != 3 or rgb.shape[:2] != indices.shape:
        raise ValueError(f"shape mismatch: image {rgb.shape} vs indices {indices.shape}")
    shares, where = _dominant(rgb, min_share)
    flat_idx = indices.reshape(-1)
    background = shares[0]
    groups: dict[int, list[ColourShare]] = {}
    for share, pos in zip(shares, where, strict=True):
        groups.setdefault(int(flat_idx[pos]), []).append(share)
    found: list[Collapse] = []
    for pal_idx, members in sorted(groups.items()):
        reps = _clusters(members, min_delta)
        if len(reps) < 2:
            continue
        name = palette.colors[pal_idx].name
        if reps[0].rgb == background.rgb:
            found.append(Collapse(name, tuple(reps[1:]), reps[0]))
        else:
            found.append(Collapse(name, tuple(reps)))
    return tuple(found)
