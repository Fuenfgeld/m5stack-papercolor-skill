from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest
from PIL import Image, ImageFont

from papercolor import config
from papercolor.card import Card, CardStyle, render_card, wrap_text
from papercolor.compare import DEFAULT_COMPARE_MODES, contact_sheet
from papercolor.config import Orientation
from papercolor.pipeline import ConvertOptions

IDEAL = config.IDEAL_PALETTE


def test_default_font_exists() -> None:
    assert Path(config.DEFAULT_FONT_PATH).is_file()
    assert Path(config.DEFAULT_BOLD_FONT_PATH).is_file()


def test_wrap_text_respects_width() -> None:
    font = ImageFont.truetype(config.DEFAULT_FONT_PATH, 20)
    text = "The quick brown fox jumps over the lazy dog " * 4
    lines = wrap_text(text, font, 200)
    assert len(lines) > 1
    assert all(font.getlength(line) <= 200 for line in lines)


def test_wrap_text_keeps_paragraphs_and_breaks_long_words() -> None:
    font = ImageFont.truetype(config.DEFAULT_FONT_PATH, 20)
    lines = wrap_text("first\n\nsecond " + "x" * 60, font, 100)
    assert lines[0] == "first"
    assert lines[1] == ""
    assert all(font.getlength(line) <= 100 for line in lines)


def test_card_uses_only_exact_palette_indices() -> None:
    card = Card(title="Weather", body="Sunny with a chance of e-ink. " * 5, accent="red")
    result = render_card(card)
    assert result.indices.shape == (600, 400)
    used = set(np.unique(result.indices).tolist())
    assert used <= set(range(6))
    assert IDEAL.index_of("red") in used
    assert IDEAL.index_of("black") in used
    assert IDEAL.index_of("white") in used


def test_card_without_accent_is_black_and_white() -> None:
    result = render_card(Card(title="T", body="b", accent=None, orientation=Orientation.LANDSCAPE))
    assert result.indices.shape == (400, 600)
    used = set(np.unique(result.indices).tolist())
    assert used <= {IDEAL.index_of("black"), IDEAL.index_of("white")}


def test_card_truncates_overflowing_body() -> None:
    result = render_card(Card(title="Long", body="word " * 3000))
    assert result.indices.shape == (600, 400)


def test_card_custom_font_path_missing() -> None:
    style = CardStyle(font_path="/nonexistent/font.ttf")
    with pytest.raises(OSError):
        render_card(Card(title="x", body="y"), style)


def test_card_rejects_unknown_accent() -> None:
    with pytest.raises(KeyError):
        render_card(Card(title="x", body="y", accent="purple"))


def test_contact_sheet_has_tile_per_mode(gradient_image: Image.Image) -> None:
    modes = DEFAULT_COMPARE_MODES[:3]
    sheet = contact_sheet(
        gradient_image, ConvertOptions(orientation=Orientation.PORTRAIT), modes, columns=2
    )
    # original + 3 modes = 4 tiles in 2 columns -> 2 rows
    assert sheet.width == 2 * 400
    assert sheet.height > 2 * 600
    assert sheet.mode == "RGB"


def test_default_compare_modes_cover_all_dithers() -> None:
    labels = [label for label, _ in DEFAULT_COMPARE_MODES]
    assert len(labels) == len(set(labels))
    assert len(labels) >= 6
