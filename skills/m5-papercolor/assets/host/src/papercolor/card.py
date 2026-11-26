"""Render simple text cards directly into exact palette colours (no anti-aliasing).

Anti-aliased text produces intermediate greys that dither into speckle on a
six-colour panel, so glyphs are rasterised 1-bit and drawn with palette indices.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from papercolor import config
from papercolor.config import Orientation, panel_size
from papercolor.palette import Palette
from papercolor.pipeline import PanelImage

logger = logging.getLogger(__name__)

Font = ImageFont.FreeTypeFont


@dataclass(frozen=True)
class CardStyle:
    font_path: str = config.DEFAULT_FONT_PATH
    bold_font_path: str = config.DEFAULT_BOLD_FONT_PATH
    title_size: int = config.CARD_TITLE_SIZE
    body_size: int = config.CARD_BODY_SIZE
    margin: int = config.CARD_MARGIN
    line_spacing: int = config.CARD_LINE_SPACING
    accent_bar_height: int = config.CARD_ACCENT_BAR_HEIGHT
    title_gap: int = config.CARD_TITLE_GAP
    background: str = "white"
    text_color: str = "black"


@dataclass(frozen=True)
class Card:
    title: str
    body: str
    accent: str | None = "red"  # palette colour name, or None for black/white only
    orientation: Orientation = Orientation.PORTRAIT


def _break_word(word: str, font: Font, max_width: int) -> list[str]:
    parts: list[str] = []
    current = ""
    for ch in word:
        if current and font.getlength(current + ch) > max_width:
            parts.append(current)
            current = ch
        else:
            current += ch
    return [*parts, current]


def _wrap_paragraph(paragraph: str, font: Font, max_width: int) -> list[str]:
    lines: list[str] = []
    current = ""
    for word in paragraph.split():
        candidate = f"{current} {word}" if current else word
        if font.getlength(candidate) <= max_width:
            current = candidate
            continue
        if current:
            lines.append(current)
        *full, current = _break_word(word, font, max_width)
        lines.extend(full)
    return [*lines, current]


def wrap_text(text: str, font: Font, max_width: int) -> tuple[str, ...]:
    """Greedy word wrap; honours newlines, breaks words longer than a line."""
    return tuple(
        line for para in text.split("\n") for line in _wrap_paragraph(para, font, max_width)
    )


def _line_height(font: Font, spacing: int) -> int:
    ascent, descent = font.getmetrics()
    return int(ascent + descent + spacing)


def _fit_lines(lines: tuple[str, ...], max_lines: int, font: Font, max_width: int) -> list[str]:
    if len(lines) <= max_lines:
        return list(lines)
    logger.warning("card text truncated: %d of %d lines fit", max_lines, len(lines))
    kept = list(lines[:max_lines])
    if not kept:
        return kept
    last = kept[-1]
    while last and font.getlength(last + config.CARD_ELLIPSIS) > max_width:
        last = last[:-1]
    return [*kept[:-1], last.rstrip() + config.CARD_ELLIPSIS]


def _draw_block(
    draw: ImageDraw.ImageDraw,
    lines: list[str],
    font: Font,
    *,
    origin: tuple[int, int],
    line_height: int,
    fill: int,
) -> int:
    x, y = origin
    for line in lines:
        draw.text((x, y), line, font=font, fill=fill)
        y += line_height
    return y


def render_card(
    card: Card, style: CardStyle | None = None, palette: Palette = config.IDEAL_PALETTE
) -> PanelImage:
    """Render a title/body card into palette indices for the panel."""
    style = style or CardStyle()
    title_font = ImageFont.truetype(style.bold_font_path, style.title_size)
    body_font = ImageFont.truetype(style.font_path, style.body_size)
    width, height = panel_size(card.orientation)
    canvas = Image.new("L", (width, height), palette.index_of(style.background))
    draw = ImageDraw.Draw(canvas)
    draw.fontmode = "1"  # 1-bit glyph rasterisation: no anti-aliasing
    text_index = palette.index_of(style.text_color)
    accent_index = palette.index_of(card.accent) if card.accent else text_index
    inner_width = width - 2 * style.margin

    y = style.margin
    if card.accent:
        draw.rectangle((0, 0, width - 1, style.accent_bar_height - 1), fill=accent_index)
        y += style.accent_bar_height
    title_lh = _line_height(title_font, style.line_spacing)
    title_lines = wrap_text(card.title, title_font, inner_width)
    y = _draw_block(
        draw, list(title_lines), title_font,
        origin=(style.margin, y), line_height=title_lh, fill=text_index,
    )  # fmt: skip
    draw.rectangle((style.margin, y, width - style.margin, y + 2), fill=accent_index)
    y += style.title_gap

    body_lh = _line_height(body_font, style.line_spacing)
    max_lines = max(0, (height - style.margin - y) // body_lh)
    body_lines = _fit_lines(
        wrap_text(card.body, body_font, inner_width), max_lines, body_font, inner_width
    )
    _draw_block(
        draw, body_lines, body_font,
        origin=(style.margin, y), line_height=body_lh, fill=text_index,
    )  # fmt: skip
    return PanelImage(np.asarray(canvas, dtype=np.uint8).copy(), card.orientation)
