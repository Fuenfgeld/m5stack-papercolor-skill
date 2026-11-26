"""Turn palette indices into viewable images."""

from __future__ import annotations

import numpy as np
from numpy.typing import NDArray
from PIL import Image

from papercolor.palette import Palette


def indices_to_rgb(indices: NDArray[np.uint8], palette: Palette) -> NDArray[np.uint8]:
    """(H, W) indices -> (H, W, 3) uint8 RGB using the palette's colours."""
    return palette.rgb_array()[indices]


def indices_to_image(indices: NDArray[np.uint8], palette: Palette) -> Image.Image:
    """(H, W) indices -> paletted ("P" mode) PIL image; small PNGs, exact colours."""
    img = Image.fromarray(np.ascontiguousarray(indices, dtype=np.uint8), "P")
    img.putpalette([v for c in palette.colors for v in c.rgb])
    return img
