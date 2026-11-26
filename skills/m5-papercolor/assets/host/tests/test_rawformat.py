from __future__ import annotations

import struct

import numpy as np
import pytest

from papercolor import config
from papercolor.rawformat import (
    RawFormatError,
    codes_to_indices,
    decode_raw,
    encode_raw,
)

IDEAL = config.IDEAL_PALETTE


def test_header_layout_and_size() -> None:
    idx = np.zeros((600, 400), dtype=np.uint8)
    data = encode_raw(idx, IDEAL)
    assert len(data) == config.RAW_HEADER_SIZE + 400 * 600 // 2
    magic, version, bpp, width, height, reserved = struct.unpack_from("<4sBBHHH", data)
    assert magic == b"PC6F"
    assert (version, bpp, width, height, reserved) == (1, 4, 400, 600, 0)


def test_nibble_order_high_nibble_is_left_pixel() -> None:
    idx = np.array([[IDEAL.index_of("red"), IDEAL.index_of("green")]], dtype=np.uint8)
    data = encode_raw(idx, IDEAL)
    assert data[config.RAW_HEADER_SIZE] == 0x36  # red=3 (left/high), green=6 (right/low)


def test_odd_width_pads_with_white_code() -> None:
    idx = np.array([[IDEAL.index_of("black")] * 3], dtype=np.uint8)
    data = encode_raw(idx, IDEAL)
    payload = data[config.RAW_HEADER_SIZE :]
    assert payload == bytes([0x00, 0x01])


def test_roundtrip_random() -> None:
    rng = np.random.default_rng(1)
    idx = rng.integers(0, 6, size=(37, 51), dtype=np.uint8)
    frame = decode_raw(encode_raw(idx, IDEAL))
    assert (frame.width, frame.height) == (51, 37)
    np.testing.assert_array_equal(codes_to_indices(frame.codes, IDEAL), idx)


def test_decode_rejects_bad_magic() -> None:
    data = bytearray(encode_raw(np.zeros((2, 2), dtype=np.uint8), IDEAL))
    data[0:4] = b"XXXX"
    with pytest.raises(RawFormatError, match="magic"):
        decode_raw(bytes(data))


def test_decode_rejects_bad_version_and_length() -> None:
    good = encode_raw(np.zeros((2, 2), dtype=np.uint8), IDEAL)
    bad_version = bytearray(good)
    bad_version[4] = 99
    with pytest.raises(RawFormatError, match="version"):
        decode_raw(bytes(bad_version))
    with pytest.raises(RawFormatError, match="length"):
        decode_raw(good[:-1])
    with pytest.raises(RawFormatError, match="short"):
        decode_raw(good[:5])


def test_decode_rejects_bad_bpp() -> None:
    data = bytearray(encode_raw(np.zeros((2, 2), dtype=np.uint8), IDEAL))
    data[5] = 8
    with pytest.raises(RawFormatError, match="bits"):
        decode_raw(bytes(data))


def test_codes_to_indices_rejects_unknown_code() -> None:
    with pytest.raises(RawFormatError, match="code"):
        codes_to_indices(np.array([[4]], dtype=np.uint8), IDEAL)


def test_encode_rejects_out_of_range_index() -> None:
    with pytest.raises(ValueError):
        encode_raw(np.array([[6]], dtype=np.uint8), IDEAL)
