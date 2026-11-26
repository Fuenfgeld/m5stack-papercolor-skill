"""Shared fixtures: all test images are generated in code (no files, no device)."""

from __future__ import annotations

import numpy as np
import pytest
from numpy.typing import NDArray
from PIL import Image


def make_gradient(width: int, height: int) -> Image.Image:
    """Photo-like synthetic image: horizontal hue sweep with vertical lightness ramp."""
    x = np.linspace(0.0, 1.0, width)[None, :]
    y = np.linspace(0.0, 1.0, height)[:, None]
    r = np.clip(np.sin(np.pi * x) * (1 - y) + y * 0.9, 0, 1)
    g = np.clip(x * (1 - y) + y * 0.5, 0, 1)
    b = np.clip((1 - x) * (1 - y) + y * 0.2, 0, 1)
    arr: NDArray[np.uint8] = (np.stack([r, g, b], axis=-1) * 255).astype(np.uint8)
    return Image.fromarray(arr, "RGB")


@pytest.fixture
def gradient_image() -> Image.Image:
    return make_gradient(48, 32)


@pytest.fixture
def flat_image() -> Image.Image:
    """Flat blocks in exact ideal palette colours (chart-like)."""
    img = Image.new("RGB", (30, 20), (255, 255, 255))
    img.paste((255, 0, 0), (0, 0, 10, 10))
    img.paste((0, 0, 255), (10, 0, 20, 10))
    img.paste((0, 255, 0), (20, 0, 30, 10))
    img.paste((0, 0, 0), (0, 10, 10, 20))
    img.paste((255, 255, 0), (10, 10, 20, 20))
    return img


CHART_BARS: dict[str, tuple[int, int, int]] = {
    "Mo": (31, 119, 180),  # matplotlib/tab10 blue
    "Tu": (255, 127, 14),  # orange
    "We": (44, 160, 44),  # green
    "Th": (214, 39, 40),  # red
    "Fr": (148, 103, 189),  # purple (light: Oklab maps it to white)
}


@pytest.fixture
def chart_image() -> Image.Image:
    """600x400 bar chart in tab10 colours: same layout idea as scripts/make_samples.py."""
    img = Image.new("RGB", (600, 400), (255, 255, 255))
    for i, colour in enumerate(CHART_BARS.values()):
        x0 = 90 + i * 100
        img.paste(colour, (x0, 150, x0 + 60, 360))
    img.paste((0, 0, 0), (60, 50, 62, 362))  # y axis
    img.paste((0, 0, 0), (60, 360, 580, 362))  # x axis
    return img
