from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest
from conftest import CHART_BARS
from PIL import Image

from papercolor import config
from papercolor.cli import main
from papercolor.rawformat import decode_raw


@pytest.fixture
def input_png(tmp_path: Path, gradient_image: Image.Image) -> Path:
    path = tmp_path / "in.png"
    gradient_image.save(path)
    return path


def test_convert_command(
    tmp_path: Path, input_png: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    stem = tmp_path / "out" / "photo"
    rc = main(
        [
            "convert",
            str(input_png),
            "-o",
            str(stem),
            "--dither",
            "atkinson",
            "--space",
            "cielab",
            "--fit",
            "cover",
            "--orientation",
            "portrait",
        ]
    )
    assert rc == 0
    assert (tmp_path / "out" / "photo.png").is_file()
    assert (tmp_path / "out" / "photo.preview.png").is_file()
    frame = decode_raw((tmp_path / "out" / "photo.bin").read_bytes())
    assert (frame.width, frame.height) == (400, 600)
    assert "photo.bin" in capsys.readouterr().out


def test_convert_with_measured_palette_override(tmp_path: Path, input_png: Path) -> None:
    pal = tmp_path / "pal.json"
    colours = {c.name: list(c.rgb) for c in config.IDEAL_PALETTE.colors}
    pal.write_text(json.dumps({"name": "test", "colors": colours}))
    rc = main(
        [
            "convert",
            str(input_png),
            "-o",
            str(tmp_path / "x"),
            "--measured-palette",
            str(pal),
            "--no-serpentine",
            "--no-compress-range",
            "--dither",
            "none",
            "--chroma-weight",
            "1.0",
            "--pin-tolerance",
            "-1",
            "--undithered-match",
            "measured",
        ]
    )
    assert rc == 0


def test_convert_missing_input_returns_error(tmp_path: Path) -> None:
    rc = main(["convert", str(tmp_path / "nope.png"), "-o", str(tmp_path / "x")])
    assert rc == 2


def test_card_command(tmp_path: Path) -> None:
    body = tmp_path / "body.txt"
    body.write_text("Hello from a file. " * 10)
    rc = main(
        [
            "card",
            "--title",
            "Hi",
            "--body-file",
            str(body),
            "--accent",
            "blue",
            "--orientation",
            "landscape",
            "-o",
            str(tmp_path / "card"),
        ]
    )
    assert rc == 0
    assert Image.open(tmp_path / "card.png").size == (600, 400)


def test_card_command_no_accent(tmp_path: Path) -> None:
    rc = main(
        [
            "card",
            "--title",
            "Hi",
            "--body",
            "text",
            "--accent",
            "none",
            "-o",
            str(tmp_path / "card"),
        ]
    )
    assert rc == 0


def test_compare_command(tmp_path: Path, input_png: Path) -> None:
    out = tmp_path / "sheet.png"
    rc = main(["compare", str(input_png), "-o", str(out), "--preview-palette", "ideal"])
    assert rc == 0
    assert Image.open(out).width > 0


def test_no_command_shows_help() -> None:
    with pytest.raises(SystemExit):
        main([])


@pytest.fixture
def chart_png(tmp_path: Path, chart_image: Image.Image) -> Path:
    path = tmp_path / "chart.png"
    chart_image.save(path)
    return path


def test_convert_none_explicit_oklab_warns_about_vanishing_bar(
    tmp_path: Path, chart_png: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    argv = ["convert", str(chart_png), "-o", str(tmp_path / "c"), "--dither", "none"]
    assert main([*argv, "--space", "oklab"]) == 0
    out = capsys.readouterr().out
    warnings = [line for line in out.splitlines() if line.startswith("warning:")]
    assert any("#9467bd" in w and "white" in w for w in warnings)


def test_convert_none_defaults_to_rgb_and_keeps_all_bars(
    tmp_path: Path, chart_png: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    stem = tmp_path / "c"
    assert main(["convert", str(chart_png), "-o", str(stem), "--dither", "none"]) == 0
    out = capsys.readouterr().out
    assert not any("vanish" in line for line in out.splitlines())
    png = np.asarray(Image.open(stem.with_suffix(".png")).convert("RGB"))
    for i in range(len(CHART_BARS)):
        assert tuple(png[250, 120 + i * 100]) != (255, 255, 255)


def test_convert_dithered_has_no_collapse_warnings(
    tmp_path: Path, chart_png: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    assert main(["convert", str(chart_png), "-o", str(tmp_path / "c"), "--dither", "bayer"]) == 0
    assert "warning:" not in capsys.readouterr().out
