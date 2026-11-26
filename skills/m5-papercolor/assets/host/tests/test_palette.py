from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

from papercolor import config
from papercolor.palette import Palette, PaletteColor, check_compatible, load_palette_json


def test_ideal_palette_has_six_pure_colours() -> None:
    pal = config.IDEAL_PALETTE
    assert pal.names == ("black", "white", "yellow", "red", "blue", "green")
    assert pal.color("red").rgb == (255, 0, 0)
    assert pal.color("white").rgb == (255, 255, 255)
    assert pal.rgb_array().shape == (6, 3)
    assert pal.rgb_array().dtype == np.uint8


def test_device_codes_follow_spectra6_controller_encoding() -> None:
    codes = dict(zip(config.IDEAL_PALETTE.names, config.IDEAL_PALETTE.codes, strict=True))
    assert codes == {"black": 0, "white": 1, "yellow": 2, "red": 3, "blue": 5, "green": 6}


def test_measured_palette_is_flagged_provisional_and_compatible() -> None:
    assert config.MEASURED_PALETTE_IS_PROVISIONAL is True
    assert "provisional" in config.MEASURED_PALETTE.name
    check_compatible(config.IDEAL_PALETTE, config.MEASURED_PALETTE)
    # measured white is darker than pure white
    assert sum(config.MEASURED_PALETTE.color("white").rgb) < 3 * 255


def test_index_of_and_unknown_colour() -> None:
    assert config.IDEAL_PALETTE.index_of("blue") == 4
    with pytest.raises(KeyError):
        config.IDEAL_PALETTE.index_of("purple")


def test_with_color_returns_new_palette() -> None:
    pal = config.MEASURED_PALETTE
    updated = pal.with_color("red", (1, 2, 3))
    assert updated.color("red").rgb == (1, 2, 3)
    assert pal.color("red").rgb != (1, 2, 3)


def test_palette_validation_rejects_bad_values() -> None:
    with pytest.raises(ValueError, match="RGB"):
        PaletteColor("x", 0, (256, 0, 0))
    with pytest.raises(ValueError, match="code"):
        PaletteColor("x", 16, (0, 0, 0))
    with pytest.raises(ValueError, match="duplicate"):
        Palette("p", (PaletteColor("a", 0, (0, 0, 0)), PaletteColor("a", 1, (1, 1, 1))))


def test_check_compatible_rejects_mismatch() -> None:
    other = Palette("o", (PaletteColor("black", 0, (0, 0, 0)),))
    with pytest.raises(ValueError, match="compatible"):
        check_compatible(config.IDEAL_PALETTE, other)


def test_load_palette_json_overrides_measured(tmp_path: Path) -> None:
    path = tmp_path / "measured.json"
    data = {name: [10, 20, 30] for name in config.IDEAL_PALETTE.names}
    path.write_text(json.dumps({"name": "calibrated", "colors": data}))
    pal = load_palette_json(path, template=config.IDEAL_PALETTE)
    assert pal.name == "calibrated"
    assert pal.color("green").rgb == (10, 20, 30)
    assert pal.codes == config.IDEAL_PALETTE.codes


def test_load_palette_json_missing_colour(tmp_path: Path) -> None:
    path = tmp_path / "bad.json"
    path.write_text(json.dumps({"colors": {"black": [0, 0, 0]}}))
    with pytest.raises(ValueError, match="missing"):
        load_palette_json(path, template=config.IDEAL_PALETTE)
