"""Command line interface: ``papercolor convert|card|compare``."""

from __future__ import annotations

import argparse
import logging
import sys
from collections.abc import Sequence
from pathlib import Path

from PIL import Image

from papercolor import config
from papercolor.card import Card, CardStyle, render_card
from papercolor.colorspace import ColorSpace
from papercolor.compare import contact_sheet
from papercolor.config import Orientation
from papercolor.fit import FitMode
from papercolor.palette import Palette, load_palette_json
from papercolor.pipeline import ConvertOptions, OutputPaths, convert_image, write_outputs
from papercolor.quantize import DitherMode, QuantizeOptions

logger = logging.getLogger("papercolor")

EXIT_OK = 0
EXIT_USAGE = 2
_AUTO = "auto"
_NO_ACCENT = "none"


def _emit(message: str) -> None:
    sys.stdout.write(message + "\n")


def _add_fit_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("input", type=Path, help="input image (any format Pillow reads)")
    p.add_argument("--orientation", choices=[_AUTO, *(o.value for o in Orientation)], default=_AUTO)
    p.add_argument("--fit", choices=[m.value for m in FitMode], default=FitMode.CONTAIN.value)
    p.add_argument(
        "--background", choices=config.IDEAL_PALETTE.names, default=config.DEFAULT_BACKGROUND,
        help="letterbox colour for --fit contain",
    )  # fmt: skip
    p.add_argument(
        "--measured-palette", type=Path,
        help="JSON with calibrated panel colours (replaces the PROVISIONAL built-in values)",
    )  # fmt: skip


def _add_quantize_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("--dither", choices=[d.value for d in DitherMode], default="floyd-steinberg")
    p.add_argument(
        "--space", choices=[s.value for s in ColorSpace], default=None,
        help="matching colour space (default: rgb for --dither none with ideal match, "
        "else oklab)",
    )  # fmt: skip
    p.add_argument("--no-serpentine", action="store_true", help="scan every row left to right")
    p.add_argument(
        "--no-compress-range", action="store_true",
        help="do not squeeze input lightness into the panel's black..white range",
    )  # fmt: skip
    p.add_argument(
        "--pin-tolerance", type=int, default=config.DEFAULT_PIN_TOLERANCE,
        help="pixels within this RGB distance of a pure palette colour stay solid; -1 disables",
    )  # fmt: skip
    p.add_argument(
        "--chroma-weight", type=float, default=config.DEFAULT_CHROMA_WEIGHT,
        help="weight of chroma vs lightness when matching in Lab spaces",
    )  # fmt: skip
    p.add_argument(
        "--undithered-match", choices=["ideal", "measured"], default="ideal",
        help="palette to match against when --dither none",
    )  # fmt: skip


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="papercolor", description=__doc__)
    parser.add_argument("-v", "--verbose", action="store_true")
    sub = parser.add_subparsers(dest="command", required=True)

    conv = sub.add_parser("convert", help="convert an image to PNG + raw framebuffer + preview")
    _add_fit_args(conv)
    _add_quantize_args(conv)
    conv.add_argument("-o", "--output", type=Path, required=True, help="output path stem")

    card = sub.add_parser("card", help="render a text card in exact palette colours")
    card.add_argument("--title", required=True)
    body = card.add_mutually_exclusive_group(required=True)
    body.add_argument("--body")
    body.add_argument("--body-file", type=Path)
    card.add_argument("--accent", choices=[*config.IDEAL_PALETTE.names, _NO_ACCENT], default="red")
    card.add_argument("--orientation", choices=[o.value for o in Orientation], default="portrait")
    card.add_argument("--font", default=config.DEFAULT_FONT_PATH)
    card.add_argument("--bold-font", default=config.DEFAULT_BOLD_FONT_PATH)
    card.add_argument("-o", "--output", type=Path, required=True, help="output path stem")

    cmp_ = sub.add_parser("compare", help="contact sheet of all quantisation modes")
    _add_fit_args(cmp_)
    cmp_.add_argument(
        "--preview-palette", choices=["measured", "ideal"], default="measured",
        help="palette used to display the tiles",
    )  # fmt: skip
    cmp_.add_argument("-o", "--output", type=Path, required=True, help="output PNG path")
    return parser


def _measured(args: argparse.Namespace) -> Palette:
    if args.measured_palette is None:
        return config.MEASURED_PALETTE
    return load_palette_json(args.measured_palette, template=config.IDEAL_PALETTE)


def _convert_options(args: argparse.Namespace, qopts: QuantizeOptions) -> ConvertOptions:
    orientation = None if args.orientation == _AUTO else Orientation(args.orientation)
    return ConvertOptions(
        orientation=orientation,
        fit=FitMode(args.fit),
        background=args.background,
        quantize=qopts,
        measured=_measured(args),
    )


def _report(paths: OutputPaths) -> None:
    _emit(f"png:     {paths.png}\nraw:     {paths.raw}\npreview: {paths.preview}")


def _cmd_convert(args: argparse.Namespace) -> int:
    qopts = QuantizeOptions(
        dither=DitherMode(args.dither),
        color_space=None if args.space is None else ColorSpace(args.space),
        serpentine=not args.no_serpentine,
        compress_range=not args.no_compress_range,
        pin_tolerance=None if args.pin_tolerance < 0 else args.pin_tolerance,
        chroma_weight=args.chroma_weight,
        undithered_uses_ideal=args.undithered_match == "ideal",
    )
    options = _convert_options(args, qopts)
    with Image.open(args.input) as img:
        result = convert_image(img, options)
    _report(write_outputs(result, args.output, options.ideal, options.measured))
    for collapse in result.collapses:
        _emit(f"warning: {collapse.message()}")
    return EXIT_OK


def _cmd_card(args: argparse.Namespace) -> int:
    body = args.body if args.body is not None else args.body_file.read_text()
    card = Card(
        title=args.title,
        body=body,
        accent=None if args.accent == _NO_ACCENT else args.accent,
        orientation=Orientation(args.orientation),
    )
    result = render_card(card, CardStyle(font_path=args.font, bold_font_path=args.bold_font))
    paths = write_outputs(result, args.output, config.IDEAL_PALETTE, config.MEASURED_PALETTE)
    _report(paths)
    return EXIT_OK


def _cmd_compare(args: argparse.Namespace) -> int:
    options = _convert_options(args, QuantizeOptions())
    display = options.measured if args.preview_palette == "measured" else options.ideal
    with Image.open(args.input) as img:
        sheet = contact_sheet(img, options, display_palette=display)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(args.output)
    _emit(f"contact sheet: {args.output}")
    return EXIT_OK


_COMMANDS = {"convert": _cmd_convert, "card": _cmd_card, "compare": _cmd_compare}


def main(argv: Sequence[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    logging.basicConfig(
        level=logging.INFO if args.verbose else logging.WARNING,
        format="%(levelname)s %(name)s: %(message)s",
    )
    try:
        return _COMMANDS[args.command](args)
    except (OSError, ValueError, KeyError) as exc:
        sys.stderr.write(f"papercolor: error: {exc}\n")
        return EXIT_USAGE


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
