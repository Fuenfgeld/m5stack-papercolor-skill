from __future__ import annotations

import numpy as np
from PIL import Image

from papercolor.config import Orientation, panel_size
from papercolor.fit import FitMode, choose_orientation, fit_image, flatten_alpha


def test_panel_size() -> None:
    assert panel_size(Orientation.PORTRAIT) == (400, 600)
    assert panel_size(Orientation.LANDSCAPE) == (600, 400)


def test_choose_orientation_auto_and_explicit() -> None:
    assert choose_orientation((800, 600), None) is Orientation.LANDSCAPE
    assert choose_orientation((600, 800), None) is Orientation.PORTRAIT
    assert choose_orientation((500, 500), None) is Orientation.PORTRAIT
    assert choose_orientation((800, 600), Orientation.PORTRAIT) is Orientation.PORTRAIT


def test_contain_letterboxes_with_background() -> None:
    src = Image.new("RGB", (200, 100), (0, 0, 0))
    out = fit_image(src, (400, 600), FitMode.CONTAIN, (255, 0, 0))
    assert out.size == (400, 600)
    arr = np.asarray(out)
    assert tuple(arr[0, 0]) == (255, 0, 0)  # letterbox
    assert tuple(arr[300, 200]) == (0, 0, 0)  # content centred


def test_cover_fills_whole_frame() -> None:
    src = Image.new("RGB", (200, 100), (0, 0, 255))
    out = fit_image(src, (400, 600), FitMode.COVER, (255, 255, 255))
    arr = np.asarray(out)
    assert out.size == (400, 600)
    assert np.all(arr == (0, 0, 255))


def test_stretch_ignores_aspect() -> None:
    src = Image.new("RGB", (10, 10), (0, 255, 0))
    out = fit_image(src, (400, 600), FitMode.STRETCH, (255, 255, 255))
    assert out.size == (400, 600)
    assert np.all(np.asarray(out) == (0, 255, 0))


def test_flatten_alpha_composites_on_background() -> None:
    src = Image.new("RGBA", (4, 4), (0, 0, 0, 0))
    out = flatten_alpha(src, (255, 255, 255))
    assert out.mode == "RGB"
    assert tuple(np.asarray(out)[0, 0]) == (255, 255, 255)


def test_flatten_alpha_converts_other_modes() -> None:
    src = Image.new("L", (4, 4), 128)
    assert flatten_alpha(src, (0, 0, 0)).mode == "RGB"
