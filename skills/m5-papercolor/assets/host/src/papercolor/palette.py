"""Palette data types. Concrete palette values live in :mod:`papercolor.config`."""

from __future__ import annotations

import json
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np
from numpy.typing import NDArray

RGB = tuple[int, int, int]
_MAX_CODE = 0xF
_MAX_CHANNEL = 255


@dataclass(frozen=True)
class PaletteColor:
    """One panel colour: a name, its 4-bit device code and an sRGB value."""

    name: str
    code: int
    rgb: RGB

    def __post_init__(self) -> None:
        if not 0 <= self.code <= _MAX_CODE:
            raise ValueError(f"device code {self.code} for {self.name!r} must fit in 4 bits")
        if len(self.rgb) != 3 or any(not 0 <= c <= _MAX_CHANNEL for c in self.rgb):
            raise ValueError(f"RGB value {self.rgb} for {self.name!r} is out of range")


@dataclass(frozen=True)
class Palette:
    """An ordered set of panel colours. Position in ``colors`` is the palette index."""

    name: str
    colors: tuple[PaletteColor, ...]

    def __post_init__(self) -> None:
        names = [c.name for c in self.colors]
        codes = [c.code for c in self.colors]
        if len(set(names)) != len(names) or len(set(codes)) != len(codes):
            raise ValueError(f"palette {self.name!r} has duplicate names or codes")

    @property
    def names(self) -> tuple[str, ...]:
        return tuple(c.name for c in self.colors)

    @property
    def codes(self) -> tuple[int, ...]:
        return tuple(c.code for c in self.colors)

    def index_of(self, name: str) -> int:
        """Return the palette index of a colour name (KeyError if unknown)."""
        try:
            return self.names.index(name)
        except ValueError:
            raise KeyError(f"colour {name!r} not in palette {self.name!r}") from None

    def color(self, name: str) -> PaletteColor:
        return self.colors[self.index_of(name)]

    def rgb_array(self) -> NDArray[np.uint8]:
        """Palette as an (N, 3) uint8 array in index order."""
        return np.array([c.rgb for c in self.colors], dtype=np.uint8)

    def with_color(self, name: str, rgb: RGB) -> Palette:
        """Return a copy with one colour's RGB value replaced."""
        idx = self.index_of(name)
        new = replace(self.colors[idx], rgb=rgb)
        return replace(self, colors=(*self.colors[:idx], new, *self.colors[idx + 1 :]))


def check_compatible(a: Palette, b: Palette) -> None:
    """Raise ValueError unless both palettes have the same names and codes in the same order."""
    if a.names != b.names or a.codes != b.codes:
        raise ValueError(f"palettes {a.name!r} and {b.name!r} are not compatible")


def load_palette_json(path: Path, template: Palette) -> Palette:
    """Load RGB values for every colour of ``template`` from JSON.

    Format: ``{"name": "...", "colors": {"black": [r, g, b], ...}}``. Order and device
    codes are taken from ``template`` so the result is always compatible with it.
    """
    data = json.loads(path.read_text())
    colours = data.get("colors", {})
    missing = [n for n in template.names if n not in colours]
    if missing:
        raise ValueError(f"palette file {path} is missing colours: {missing}")
    result = template
    for name in template.names:
        r, g, b = (int(v) for v in colours[name])
        result = result.with_color(name, (r, g, b))
    return replace(result, name=str(data.get("name", path.stem)))
