"""Compact raw framebuffer format ("PC6F") for upload to the device.

Layout (all integers little-endian)::

    offset size  field
    0      4     magic  b"PC6F"
    4      1     format version (1)
    5      1     bits per pixel (4)
    6      2     width  in pixels (uint16)
    8      2     height in pixels (uint16)
    10     2     reserved, must be 0
    12     ...   pixel data, row-major, top row first, ceil(width / 2) bytes per row

Each byte holds two pixels: the HIGH nibble is the left (even x) pixel, the LOW
nibble the right (odd x) pixel. Nibble values are device colour codes (see
``config.IDEAL_PALETTE``). When width is odd, the final low nibble of each row is
padding and holds the white code.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

import numpy as np
from numpy.typing import NDArray

from papercolor import config
from papercolor.palette import Palette

_LOW_NIBBLE = 0x0F


class RawFormatError(ValueError):
    """Raised when raw framebuffer data is malformed."""


@dataclass(frozen=True)
class RawFrame:
    width: int
    height: int
    codes: NDArray[np.uint8]  # (height, width) device colour codes


def _row_bytes(width: int) -> int:
    return (width + 1) // 2


def encode_raw(indices: NDArray[np.uint8], palette: Palette) -> bytes:
    """Encode (H, W) palette indices as a PC6F framebuffer using ``palette`` codes."""
    if indices.ndim != 2 or (indices.size and int(indices.max()) >= len(palette.colors)):
        raise ValueError("indices must be 2-D and within the palette range")
    height, width = indices.shape
    codes = np.array(palette.codes, dtype=np.uint8)[indices]
    if width % 2:
        pad_code = palette.color(config.RAW_PAD_COLOR).code
        codes = np.pad(codes, ((0, 0), (0, 1)), constant_values=pad_code)
    packed = (codes[:, 0::2] << 4) | codes[:, 1::2]
    header = struct.pack(
        config.RAW_HEADER_STRUCT,
        config.RAW_MAGIC,
        config.RAW_VERSION,
        config.RAW_BITS_PER_PIXEL,
        width,
        height,
        0,
    )
    return header + packed.astype(np.uint8).tobytes()


def decode_raw(data: bytes) -> RawFrame:
    """Decode a PC6F framebuffer into device codes (validates header and length)."""
    if len(data) < config.RAW_HEADER_SIZE:
        raise RawFormatError("data too short for header")
    magic, version, bpp, width, height, _ = struct.unpack_from(config.RAW_HEADER_STRUCT, data)
    if magic != config.RAW_MAGIC:
        raise RawFormatError(f"bad magic {magic!r}")
    if version != config.RAW_VERSION:
        raise RawFormatError(f"unsupported version {version}")
    if bpp != config.RAW_BITS_PER_PIXEL:
        raise RawFormatError(f"unsupported bits per pixel {bpp}")
    expected = config.RAW_HEADER_SIZE + _row_bytes(width) * height
    if len(data) != expected:
        raise RawFormatError(f"payload length {len(data)} != expected {expected}")
    flat = np.frombuffer(data, dtype=np.uint8, offset=config.RAW_HEADER_SIZE)
    packed = flat.reshape(height, _row_bytes(width))
    codes = np.empty((height, packed.shape[1] * 2), dtype=np.uint8)
    codes[:, 0::2] = packed >> 4
    codes[:, 1::2] = packed & _LOW_NIBBLE
    return RawFrame(width=width, height=height, codes=codes[:, :width].copy())


def codes_to_indices(codes: NDArray[np.uint8], palette: Palette) -> NDArray[np.uint8]:
    """Map device codes back to palette indices."""
    lut = np.full(_LOW_NIBBLE + 1, 0xFF, dtype=np.uint8)
    for idx, code in enumerate(palette.codes):
        lut[code] = idx
    out = lut[codes]
    if np.any(out == 0xFF):
        raise RawFormatError("data contains a colour code not in the palette")
    return out
