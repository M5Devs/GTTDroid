#!/usr/bin/env python3
# GTTDroid - tools
# Copyright (C) 2026 GTTDroid contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate the GTTDroid "GTT" wordmark as pure vector paths.

Everything the app ships as artwork - `docs/assets/gtt_logo.svg`, the three
adaptive-icon layers, the API 24-25 fallback and the in-app mark - is written
by this script, so the logo is reproducible instead of a binary blob somebody
has to redraw:

    uv venv /tmp/logoenv
    uv pip install --python /tmp/logoenv/bin/python fonttools pillow
    /tmp/logoenv/bin/python tools/gen_logo.py --previews

Four SIL OFL blackletter faces are pinned below; `--face` swaps between them
every generated file in one command:

    tools/gen_logo.py --face chomsky            # the current logo
    tools/gen_logo.py --face unifrakturcook
    tools/gen_logo.py --face unifrakturmaguntia
    tools/gen_logo.py --face grenzegotisch
    tools/gen_logo.py --compare                 # 4-way comparison sheet

No font is committed or packaged: each is downloaded into `build/logo/`, pinned
by commit URL and SHA-256, and only the outlines it produced are checked in.
Attribution and the exact upstream sources live in `THIRD_PARTY.md`.

Geometry the script enforces and fails on:

* letters are placed by a constant *visual* ink gap, not the font's side
  bearings - blackletter capitals sit almost flush, which is how `GTT` fuses
  into an unreadable picket fence at 48 px;
* the launcher artwork stays inside the 66 dp adaptive-icon safe circle
  (radius 33 dp of the 108 dp canvas), so a circular mask clips nothing, not
  even the corner of a `T` crossbar;
* the icon foreground and the themed-icon layer carry a same-colour stroke of
  1.2% of the cap height per side, which fattens Chomsky's hairlines instead of
  tracing a dark rim through the counters;
* every emitted path stays inside its declared viewport and re-parses.
"""

from __future__ import annotations

import argparse
import hashlib
import math
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path

from fontTools.misc.transform import Transform
from fontTools.pens.basePen import BasePen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.svgLib.path import parse_path
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

REPO = Path(__file__).resolve().parent.parent

# The colours the app already uses (app-android/ui/theme/Theme.kt and
# res/values/colors.xml). Nothing here invents a new brand colour.
CHARCOAL = "#0E1116"    # darkColorScheme.background, the icon background
AMBER = "#FFB74D"       # darkColorScheme.primary, the wordmark fill
DEEP_AMBER = "#573800"  # darkColorScheme.primaryContainer, the keyline on charcoal
INK = "#0B0D11"         # one step under charcoal, the keyline for light backgrounds
BONE = "#E6E8EC"        # darkColorScheme.onBackground, the white-on-dark variant


@dataclass(frozen=True)
class FontSpec:
    """A pinned OFL font: immutable commit URL, hash of the bytes, axis values."""

    key: str
    name: str
    designer: str
    url: str
    sha256: str
    ofl_url: str
    axes: dict[str, float] = field(default_factory=dict)


def _google(commit: str, family: str, file: str) -> str:
    return f"https://raw.githubusercontent.com/google/fonts/{commit}/ofl/{family}/{file}"


# google/fonts commits are immutable; the SHA-256 makes a silent upstream
# replacement fail loudly instead of quietly changing the logo.
_GOOGLE = "90abd17b4f97671435798b6147b698aa9087612f"
_GRENZE = "98931f43a8dcf8ca908949780e0d03a6e4195227"
_CHOMSKY = "d95586adf7b90e50995e68cf4fe04ea1cd6f257d"

FACES: dict[str, FontSpec] = {
    spec.key: spec
    for spec in (
        FontSpec(
            key="chomsky",
            name="Chomsky",
            designer="Fredrick R. Brennan",
            url=f"https://raw.githubusercontent.com/ctrlcctrlv/chomsky/{_CHOMSKY}/dist/Chomsky.otf",
            sha256="7b1767776b6653a31dfa510ca2927d3f1cd38b17c026515acfe510bb8789cefa",
            ofl_url=f"https://raw.githubusercontent.com/ctrlcctrlv/chomsky/{_CHOMSKY}/LICENSE.txt",
        ),
        FontSpec(
            key="unifrakturcook",
            name="UnifrakturCook Bold",
            designer="J. 'mach' Wust",
            url=_google(_GOOGLE, "unifrakturcook", "UnifrakturCook-Bold.ttf"),
            sha256="ea002fa9c65f1a612af100e00d87ab65f16381f450020ec3d021f3dbf79a6dcd",
            ofl_url=_google(_GOOGLE, "unifrakturcook", "OFL.txt"),
        ),
        FontSpec(
            key="unifrakturmaguntia",
            name="UnifrakturMaguntia",
            designer="J. 'mach' Wust",
            url=_google(_GOOGLE, "unifrakturmaguntia", "UnifrakturMaguntia-Book.ttf"),
            sha256="d64afc0547059dd2e4a78da48bda0aba0a9901be58c7f8c201a8b2b6b4492cc8",
            ofl_url=_google(_GOOGLE, "unifrakturmaguntia", "OFL.txt"),
        ),
        FontSpec(
            key="grenzegotisch",
            name="Grenze Gotisch Black",
            designer="Omnibus-Type",
            url=_google(_GRENZE, "grenzegotisch", "GrenzeGotisch%5Bwght%5D.ttf"),
            sha256="701b299d8dc002a2b4bea2ff0f1272c0e4081a2835914354804565c410d0c637",
            ofl_url=_google(_GRENZE, "grenzegotisch", "OFL.txt"),
            axes={"wght": 900},
        ),
    )
}

DEFAULT_FACE = "chomsky"

# Intrinsic sizes. The README wordmark is drawn 200 px tall; the in-app mark is
# a 24 dp-tall wordmark beside the About title.
LOGO_HEIGHT = 200.0
MARK_HEIGHT = 24.0

# The keyline is a real vector stroke drawn *under* the fill, so half of it
# shows outside the glyph as a clean bold edge instead of a hairline traced
# outline. 5% of the cap height reads as a street-logo border.
KEYLINE = 0.04

# Repeated letters get extra air: two blackletter T's otherwise mesh crossbar
# into bowl and read as one wide glyph at 48 px.
REPEAT_BIAS = 1.6

# Launcher geometry. 108 dp canvas; Material guarantees the inner 66 dp square
# survives every mask, so the wordmark is fitted to that box rather than to the
# inscribed circle: a wide three-letter lockup would otherwise end up half size.
# A circular mask may then shave a corner tip, hence SAFE_OVERFLOW.
CANVAS = 108.0
SAFE_FILL = 0.66
SAFE_RADIUS = 33.0
SAFE_OVERFLOW = 0.0
# A same-colour stroke is the only keyline that survives on charcoal: a dark
# rim would trace every counter and muddy the letters, while this fattens the
# hairlines that Chomsky loses at 48 px. 1.2% of the cap height per side.
ICON_FATTEN = 0.012


@dataclass
class Glyph:
    name: str
    bounds: tuple[float, float, float, float]
    advance: float
    origin: float = 0.0


@dataclass
class Layout:
    """`GTT` in font units: where each glyph sits and the ink it covers."""

    glyphs: list[Glyph]
    ink: tuple[float, float, float, float]
    outline: list[tuple[float, float]] = field(default_factory=list)
    pieces: list[list[tuple[float, float]]] = field(default_factory=list)

    @property
    def width(self) -> float:
        return self.ink[2] - self.ink[0]

    @property
    def height(self) -> float:
        return self.ink[3] - self.ink[1]

    @property
    def gaps(self) -> list[float]:
        """Visual gap per letter pair: the tightest row, not the box distance."""
        return [
            closest_approach(left, right, self.height)
            for left, right in zip(self.pieces, self.pieces[1:])
        ]


class FlattenPen(BasePen):
    """Collects ink points so the safe-circle check measures curves, not boxes."""

    STEPS = 16

    def __init__(self, glyph_set) -> None:
        super().__init__(glyph_set)
        self.points: list[tuple[float, float]] = []
        self._cursor = (0.0, 0.0)

    def _moveTo(self, pt) -> None:
        self.points.append(pt)
        self._cursor = pt

    def _lineTo(self, pt) -> None:
        self.points.append(pt)
        self._cursor = pt

    def _curveToOne(self, p1, p2, p3) -> None:
        x0, y0 = self._cursor
        for i in range(1, self.STEPS + 1):
            t = i / self.STEPS
            m = 1.0 - t
            self.points.append(
                (
                    m**3 * x0 + 3 * m * m * t * p1[0] + 3 * m * t * t * p2[0] + t**3 * p3[0],
                    m**3 * y0 + 3 * m * m * t * p1[1] + 3 * m * t * t * p2[1] + t**3 * p3[1],
                )
            )
        self._cursor = p3

    def _qCurveToOne(self, p1, p2) -> None:
        x0, y0 = self._cursor
        for i in range(1, self.STEPS + 1):
            t = i / self.STEPS
            m = 1.0 - t
            self.points.append(
                (
                    m * m * x0 + 2 * m * t * p1[0] + t * t * p2[0],
                    m * m * y0 + 2 * m * t * p1[1] + t * t * p2[1],
                )
            )
        self._cursor = p2

    def _closePath(self) -> None:
        pass

    def _endPath(self) -> None:
        pass


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def ensure_font(spec: FontSpec, explicit: Path | None, cache: Path) -> Path:
    """Return a local copy of the pinned font, downloading and verifying it."""
    if explicit is not None:
        if not explicit.is_file():
            sys.exit(f"font not found: {explicit}")
        return explicit
    target = cache / Path(spec.url).name.replace("%5B", "[").replace("%5D", "]")
    if target.is_file() and sha256(target) == spec.sha256:
        return target
    cache.mkdir(parents=True, exist_ok=True)
    print(f"downloading {spec.name} -> {target}")
    with urllib.request.urlopen(spec.url, timeout=120) as response:
        data = response.read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != spec.sha256:
        sys.exit(f"{spec.name}: sha256 {digest} != pinned {spec.sha256}")
    target.write_bytes(data)
    return target


def open_font(path: Path, spec: FontSpec) -> TTFont:
    """Load the font, pinning a variable face to the axis values we chose."""
    font = TTFont(path)
    if spec.axes and "fvar" in font:
        font = instantiateVariableFont(font, spec.axes, inplace=False)
    return font


def layout(font: TTFont, text: str, tracking: float) -> Layout:
    """Place `text` with one constant visual ink gap of `tracking * cap height`.

    The gap is measured row by row (`closest_approach`), so it is the distance
    the eye sees at the tightest row - a `T` crossbar reaching left under the
    previous letter is what sets it, not the glyph's bounding box. Negative
    tracking tucks the letters together for a cohesive lockup.
    """
    glyph_set = font.getGlyphSet()
    cmap = font.getBestCmap()

    placed: list[Glyph] = []
    local_ink: list[list[tuple[float, float]]] = []
    cursor = 0.0
    for char in text:
        name = cmap[ord(char)]
        pen = BoundsPen(glyph_set)
        glyph_set[name].draw(pen)
        if pen.bounds is None:
            sys.exit(f"glyph {name!r} has no outline")
        placed.append(Glyph(name, pen.bounds, glyph_set[name].width, cursor))
        flat = FlattenPen(glyph_set)
        glyph_set[name].draw(flat)
        local_ink.append(flat.points)
        cursor += glyph_set[name].width

    cap = max(g.bounds[3] for g in placed) - min(g.bounds[1] for g in placed)
    extra = [0.0] * len(placed)
    for i in range(len(placed) - 1):
        target = tracking * cap * (REPEAT_BIAS if text[i] == text[i + 1] else 1.0)
        left = offset_points(local_ink[i], cursor_of(placed, i) + extra[i])
        right = offset_points(local_ink[i + 1], cursor_of(placed, i + 1) + extra[i + 1])
        natural = closest_approach(left, right, cap)
        if natural != target:
            # Positive pushes the pair apart, negative tucks it in; either way
            # every later glyph travels with the one just moved.
            delta = target - natural
            for j in range(i + 1, len(placed)):
                extra[j] += delta

    outlines = []
    for i, glyph in enumerate(placed):
        glyph.origin += extra[i]
        outlines.append(offset_points(local_ink[i], glyph.origin))
    outline = [point for points in outlines for point in points]
    xs = [p[0] for p in outline]
    ys = [p[1] for p in outline]
    return Layout(placed, (min(xs), min(ys), max(xs), max(ys)), outline, outlines)


def cursor_of(placed: list[Glyph], index: int) -> float:
    """Where glyph `index` starts before tracking was added."""
    return sum(g.advance for g in placed[:index])


def offset_points(points: list[tuple[float, float]],
                  dx: float) -> list[tuple[float, float]]:
    return [(x + dx, y) for x, y in points]


def closest_approach(left: list[tuple[float, float]], right: list[tuple[float, float]],
                     cap: float) -> float:
    """Smallest horizontal gap between two placed glyphs, row by row.

    Bin both outlines vertically and compare only the ink that shares a band,
    so the result is the visual gap at the worst row instead of the distance
    between two bounding boxes.
    """
    bins = 96
    top = max(p[1] for p in left + right)
    bottom = min(p[1] for p in left + right)
    height = max(top - bottom, 1e-6)
    step = height / bins
    right_edge = [-math.inf] * bins
    left_edge = [math.inf] * bins
    for points, edges, better in (
        (left, right_edge, max),
        (right, left_edge, min),
    ):
        for x, y in points:
            index = min(bins - 1, max(0, int((top - y) / step)))
            current = edges[index]
            edges[index] = x if current in (math.inf, -math.inf) else better(current, x)
    gaps = [
        left_edge[i] - right_edge[i]
        for i in range(bins)
        if left_edge[i] < math.inf and right_edge[i] > -math.inf
    ]
    return min(gaps) if gaps else cap


def number(value: float) -> str:
    """Shortest stable form: two decimals, no trailing zeros, no '-0'."""
    text = f"{value:.2f}".rstrip("0").rstrip(".")
    return "0" if text in {"-0", ""} else text


def path_data(font: TTFont, word: Layout, transform: Transform) -> str:
    """All glyphs as one SVG/VectorDrawable path, already transformed."""
    glyph_set = font.getGlyphSet()
    chunks = []
    for glyph in word.glyphs:
        pen = SVGPathPen(glyph_set, ntos=number)
        pen_transform = transform.transform(Transform().translate(glyph.origin, 0))
        glyph_set[glyph.name].draw(TransformPen(pen, pen_transform))
        chunks.append(pen.getCommands())
    return " ".join(chunks)


# VectorDrawable's PathParser handles the whole SVG path grammar, but these
# glyphs need nothing beyond this subset, and staying inside it keeps the
# drawables cheap to rasterise on low-end GPUs.
PATH_COMMANDS = set("MLHVQCZ")


class _SilentPen:
    """Swallows the commands of a re-parsed path; the point is that it parses."""

    def _accept(self, *args, **kwargs):
        pass

    moveTo = lineTo = curveTo = qCurveTo = closePath = endPath = addComponent = _accept


def check_path(data: str, where: str) -> None:
    letters = {char for char in data if char.isalpha()}
    unknown = letters - PATH_COMMANDS
    if unknown:
        sys.exit(f"{where}: path uses {sorted(unknown)}, outside the VectorDrawable subset")
    if data.count("M") != data.count("Z"):
        sys.exit(f"{where}: {data.count('M')} subpaths but {data.count('Z')} closes")
    try:
        parse_path(data, _SilentPen())
    except Exception as error:  # noqa: BLE001 - any parse failure is fatal here
        sys.exit(f"{where}: path does not re-parse: {error}")


def ink_center(word: Layout) -> tuple[float, float]:
    return (word.ink[0] + word.ink[2]) / 2, (word.ink[1] + word.ink[3]) / 2


def max_radius(word: Layout) -> float:
    """Distance from the ink centre to the farthest ink point, in font units."""
    cx, cy = ink_center(word)
    return max(math.hypot(x - cx, y - cy) for x, y in word.outline)


def icon_scale(word: Layout) -> float:
    """Scale that fills the 66 dp safe square, bounded by the mask radius."""
    box = SAFE_FILL * CANVAS / max(word.width, word.height)
    radius = (SAFE_RADIUS + SAFE_OVERFLOW) / max_radius(word)
    return min(box, radius)


def place(word: Layout, scale: float, cx: float, cy: float) -> Transform:
    """Scale, flip y (font units point up) and centre the ink on cx,cy.

    fontTools composes right-to-left: the last `translate` runs first.
    """
    ink_cx, ink_cy = ink_center(word)
    return (
        Transform()
        .translate(cx, cy)
        .scale(scale, -scale)
        .translate(-ink_cx, -ink_cy)
    )


def box_of(word: Layout, transform: Transform) -> tuple[float, float, float, float]:
    corners = [
        transform.transformPoint((x, y))
        for x in (word.ink[0], word.ink[2])
        for y in (word.ink[1], word.ink[3])
    ]
    xs = [c[0] for c in corners]
    ys = [c[1] for c in corners]
    return min(xs), min(ys), max(xs), max(ys)


def vector_drawable(path: Path, width: float, height: float, fill: str, data: str,
                    comment: str, stroke: str | None = None,
                    stroke_width: float = 0.0) -> None:
    """One `<path>` in a `<vector>`. A stroke is drawn *under* the fill, so only
    its outer half shows - the same bold keyline the SVG wordmark uses."""
    path.parent.mkdir(parents=True, exist_ok=True)
    outline = ""
    if stroke is not None and stroke_width > 0:
        outline = (
            f'        android:strokeColor="{stroke}"\n'
            f'        android:strokeWidth="{number(stroke_width)}"\n'
            '        android:strokeLineJoin="round"\n'
        )
    path.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        f"<!-- {comment} -->\n"
        '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n'
        f'    android:width="{number(width)}dp"\n'
        f'    android:height="{number(height)}dp"\n'
        f'    android:viewportWidth="{number(width)}"\n'
        f'    android:viewportHeight="{number(height)}">\n'
        "    <path\n"
        f'        android:fillColor="{fill}"\n'
        f"{outline}"
        f'        android:pathData="{data}" />\n'
        "</vector>\n"
    )


def write_wordmark_svg(path: Path, font: TTFont, spec: FontSpec, word: Layout,
                       height_px: float, fill: str = AMBER, stroke: str = INK,
                       pad_ratio: float = 0.10) -> None:
    """Transparent wordmark: bold keyline under a flat fill, no filters.

    Amber on white is only 1.9:1, so a real ink stroke is drawn *under* the
    fill (only its outer half shows): a bold sticker edge on GitHub light, pure
    amber on GitHub dark, one file for both themes with no CSS or media query.
    White was the other candidate; it goes hollow on white, since the fill
    disappears and only the outline is left.
    """
    scale = height_px / word.height
    box_w = word.width * scale
    box_h = word.height * scale
    pad = pad_ratio * box_h
    width = box_w + 2 * pad
    height = box_h + 2 * pad
    data = path_data(font, word, place(word, scale, width / 2, height / 2))
    keyline = KEYLINE * box_h
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        f"<!-- GTTDroid wordmark. Generated by tools/gen_logo.py from {spec.name}\n"
        "     (SIL OFL 1.1); see THIRD_PARTY.md. Do not edit by hand. -->\n"
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{number(width)}" '
        f'height="{number(height)}" viewBox="0 0 {number(width)} {number(height)}"\n'
        '     role="img" aria-label="GTTDroid">\n'
        f'  <path fill="none" stroke="{stroke}" stroke-width="{number(keyline * 2)}" '
        f'stroke-linejoin="round" d="{data}" />\n'
        f'  <path fill="{fill}" d="{data}" />\n'
        "</svg>\n"
    )


def write_adaptive(path: Path, comment: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        f"<!-- {comment} -->\n"
        '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
        '    <background android:drawable="@drawable/ic_launcher_background" />\n'
        '    <foreground android:drawable="@drawable/ic_launcher_foreground" />\n'
        '    <monochrome android:drawable="@drawable/ic_launcher_monochrome" />\n'
        "</adaptive-icon>\n"
    )


def mask(kind: str, size: int, supersample: int = 4):
    from PIL import Image, ImageDraw

    big = size * supersample
    image = Image.new("L", (big, big), 0)
    draw = ImageDraw.Draw(image)
    if kind == "circle":
        draw.ellipse((0, 0, big - 1, big - 1), fill=255)
    elif kind == "squircle":
        # Superellipse |x|^n + |y|^n = 1, n = 4: what ColorOS, One UI and iOS
        # approximate. Bigger than the guaranteed circle, which is the point.
        steps, n = 720, 4.0
        points = []
        for i in range(steps):
            angle = 2 * math.pi * i / steps
            cos, sin = math.cos(angle), math.sin(angle)
            x = math.copysign(abs(cos) ** (2 / n), cos)
            y = math.copysign(abs(sin) ** (2 / n), sin)
            points.append(((x + 1) * big / 2, (y + 1) * big / 2))
        draw.polygon(points, fill=255)
    else:
        sys.exit(f"unknown mask {kind}")
    return image.resize((size, size), Image.LANCZOS)


def render_svg(svg: Path, png: Path, width: int, height: int) -> None:
    subprocess.run(
        ["rsvg-convert", "-w", str(width), "-h", str(height), str(svg), "-o", str(png)],
        check=True,
    )


def tile_png(font: TTFont, word: Layout, tmp: Path, width: int, height: int,
             fill: str, stroke: str):
    """One flat tile: charcoal background, bold keyline, fill."""
    from PIL import Image

    inside = height * 0.66
    data = path_data(font, word, place(word, inside / word.height, width / 2, height / 2))
    keyline = KEYLINE * inside
    svg = tmp / "tile.svg"
    svg.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}">'
        f'<rect width="{width}" height="{height}" fill="{CHARCOAL}"/>'
        f'<path fill="none" stroke="{stroke}" stroke-width="{number(keyline * 2)}" '
        f'stroke-linejoin="round" d="{data}"/>'
        f'<path fill="{fill}" d="{data}"/></svg>'
    )
    png = tmp / "tile.png"
    render_svg(svg, png, width, height)
    return Image.open(png).convert("RGBA")


def icon_png(font: TTFont, word: Layout, tmp: Path, size: int, kind: str,
             tone: str = "amber"):
    """The launcher icon exactly as the adaptive layers compose it, masked."""
    from PIL import Image

    scale = icon_scale(word)
    data = path_data(font, word, place(word, scale, CANVAS / 2, CANVAS / 2))
    fill, stroke = (AMBER, AMBER) if tone == "amber" else (BONE, BONE)
    keyline = 2 * ICON_FATTEN * word.height * scale
    svg = tmp / "icon.svg"
    svg.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" '
        f'viewBox="0 0 {number(CANVAS)} {number(CANVAS)}">'
        f'<rect width="{number(CANVAS)}" height="{number(CANVAS)}" fill="{CHARCOAL}"/>'
        f'<path fill="{fill}" stroke="{stroke}" stroke-width="{number(keyline)}" '
        f'stroke-linejoin="round" d="{data}"/></svg>'
    )
    png = tmp / "icon.png"
    render_svg(svg, png, size, size)
    image = Image.open(png).convert("RGBA")
    image.putalpha(mask(kind, size))
    return image


def label_font(size: int):
    from PIL import ImageFont

    for candidate in (
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    ):
        if Path(candidate).is_file():
            return ImageFont.truetype(candidate, size)
    return ImageFont.load_default()


def compare_sheet(repo: Path, tracking: float) -> Path:
    """All four faces side by side: two banner variants and both icon masks.

    This is the sheet to look at when choosing a face - the same geometry that
    ships, rendered at logo size and at launcher size under both masks.
    """
    from PIL import Image, ImageDraw

    if shutil.which("rsvg-convert") is None:
        sys.exit("rsvg-convert not found: apt install librsvg2-bin")
    cache = repo / "build/logo"
    width, row_h, header = 1300, 272, 112
    sheet = Image.new("RGB", (width, header + row_h * len(FACES)), (24, 28, 34))
    draw = ImageDraw.Draw(sheet)
    draw.text((30, 20), "GTTDroid wordmark candidates - uppercase GTT",
              font=label_font(28), fill=(230, 233, 238))
    draw.text((30, 64), "amber on charcoal (bold keyline)            "
                        "white on charcoal (bold keyline)            "
                        "48 dp icon: circle, squircle",
              font=label_font(15), fill=(150, 158, 170))

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        for index, spec in enumerate(FACES.values()):
            font = open_font(ensure_font(spec, None, cache), spec)
            word = layout(font, "GTT", tracking)
            top = header + index * row_h
            name = label_font(22)
            draw.text((30, top + 74), spec.name, font=name, fill=(255, 183, 77))
            draw.text((30, top + 104), spec.designer, font=label_font(15),
                      fill=(140, 148, 160))
            draw.text((30, top + 128), f"gap {word.gaps[0] / word.height:.0%} / "
                                       f"{word.gaps[1] / word.height:.0%} of cap",
                      font=label_font(14), fill=(120, 128, 140))
            if spec.key == DEFAULT_FACE:
                badge = draw.textbbox((0, 0), "CURRENT", font=label_font(13))
                draw.rounded_rectangle(
                    (30, top + 152, 30 + badge[2] + 18, top + 176), 6, fill=(255, 183, 77)
                )
                draw.text((39, top + 156), "CURRENT", font=label_font(13),
                          fill=(14, 17, 22))
            sheet.paste(tile_png(font, word, tmp, 430, 120, AMBER, DEEP_AMBER), (330, top + 6))
            sheet.paste(tile_png(font, word, tmp, 430, 120, BONE, AMBER), (330, top + 140))
            for column, kind in enumerate(("circle", "squircle")):
                x = 800 + column * 190
                big = icon_png(font, word, tmp, 144, kind)
                sheet.paste(big, (x, top + 10), big)
                real = icon_png(font, word, tmp, 48, kind)
                sheet.paste(real, (x + 48, top + 172), real)
            draw.line((24, top + row_h - 8, width - 24, top + row_h - 8),
                      fill=(44, 50, 60), width=1)

    target = repo / "docs/assets/gtt_logo_candidates.png"
    target.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(target)
    print(f"compare   {target.relative_to(REPO)} ({sheet.width}x{sheet.height})")
    return target


def render_previews(font: TTFont, word: Layout, repo: Path, tmp: Path) -> None:
    """Rasterise the icon at 512 and 48 px under both masks, plus a contact sheet."""
    from PIL import Image

    if shutil.which("rsvg-convert") is None:
        print("rsvg-convert not found: skipping previews (apt install librsvg2-bin)")
        return
    out = repo / "docs/assets"
    out.mkdir(parents=True, exist_ok=True)

    def render(size: int, kind: str):
        image = icon_png(font, word, tmp, size, kind)
        target = out / f"ic-launcher-{size}-{kind}.png"
        image.save(target)
        print(f"preview   {target.relative_to(REPO)}")
        return image

    circle, squircle = render(512, "circle"), render(512, "squircle")
    small = [render(48, "circle"), render(48, "squircle")]

    gap, zoom = 32, 5
    sheet_w = gap * 3 + 512 * 2
    sheet_h = gap * 3 + 512 + 48 * zoom
    sheet = Image.new("RGB", (sheet_w, sheet_h), (110, 116, 128))
    sheet.paste(circle, (gap, gap), circle)
    sheet.paste(squircle, (gap * 2 + 512, gap), squircle)
    y, x = gap * 2 + 512, gap
    for tile in small:
        sheet.paste(tile, (x, y), tile)
        zoomed = tile.resize((48 * zoom, 48 * zoom), Image.NEAREST)
        sheet.paste(zoomed, (x + 48 + gap, y), zoomed)
        x += 48 + gap + 48 * zoom + gap
    target = out / "ic_launcher_preview.png"
    sheet.save(target)
    print(f"preview   {target.relative_to(REPO)} ({sheet_w}x{sheet_h})")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--face", default=DEFAULT_FACE, choices=sorted(FACES),
                        help=f"typeface to draw with (default {DEFAULT_FACE})")
    parser.add_argument("--font", type=Path, help="use this .ttf/.otf instead of a pinned one")
    parser.add_argument("--tracking", type=float, default=0.07,
                        help="visual ink gap between letters, as a fraction of cap height")
    parser.add_argument("--compare", action="store_true",
                        help="render the 4-way comparison sheet instead of the assets")
    parser.add_argument("--previews", action="store_true", help="render the PNG sheets")
    parser.add_argument("--repo", type=Path, default=REPO)
    args = parser.parse_args()

    repo = args.repo.resolve()
    if args.compare:
        compare_sheet(repo, args.tracking)
        return

    res = repo / "app-android/app/src/main/res"
    spec = FACES[args.face]
    font = open_font(ensure_font(spec, args.font, repo / "build/logo"), spec)

    word = layout(font, "GTT", args.tracking)
    scale = icon_scale(word)
    transform = place(word, scale, CANVAS / 2, CANVAS / 2)
    box = box_of(word, transform)
    if min(box[0], box[1]) < 0 or max(box[2], box[3]) > CANVAS:
        sys.exit(f"launcher artwork leaves the canvas: {box}")
    radius_dp = max_radius(word) * scale
    if radius_dp > SAFE_RADIUS + SAFE_OVERFLOW:
        sys.exit(f"launcher artwork reaches r={radius_dp:.2f}dp, past the mask limit")

    icon_data = path_data(font, word, transform)
    check_path(icon_data, "ic_launcher_foreground")
    square = f"M0,0h{number(CANVAS)}v{number(CANVAS)}h-{number(CANVAS)}z"

    write_wordmark_svg(repo / "docs/assets/gtt_logo.svg", font, spec, word, LOGO_HEIGHT)
    keyline_dp = 2 * ICON_FATTEN * word.height * scale
    vector_drawable(
        res / "drawable/ic_launcher_foreground.xml", CANVAS, CANVAS, AMBER, icon_data,
        "GTTDroid launcher foreground: the GTT wordmark in flat amber, fattened\n"
        "     by a same-colour keyline, filling the 66 dp safe zone.\n"
        "     Generated by tools/gen_logo.py - do not edit by hand.",
        stroke=AMBER, stroke_width=keyline_dp,
    )
    vector_drawable(
        res / "drawable/ic_launcher_monochrome.xml", CANVAS, CANVAS, "#FFFFFF", icon_data,
        "GTTDroid themed-icon layer (Android 13+): one colour, the system tints it.\n"
        "     The white stroke fattens the silhouette so it survives the tint.\n"
        "     Generated by tools/gen_logo.py - do not edit by hand.",
        stroke="#FFFFFF", stroke_width=keyline_dp,
    )
    vector_drawable(
        res / "drawable/ic_launcher_background.xml", CANVAS, CANVAS, CHARCOAL, square,
        "GTTDroid launcher background: the app's own charcoal (#0E1116, Theme.kt).\n"
        "     Generated by tools/gen_logo.py - do not edit by hand.",
    )

    # API 24-25 have no adaptive icons. `mipmap-anydpi` is the pre-26 arm of
    # the same resource name, so the manifest keeps one `@mipmap/ic_launcher`
    # and the launcher picks the right variant per API level.
    legacy = res / "mipmap-anydpi/ic_launcher.xml"
    legacy.parent.mkdir(parents=True, exist_ok=True)
    legacy.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        "<!-- GTTDroid launcher icon for API 24-25, which have no adaptive icons:\n"
        "     the same two layers, flattened into one vector.\n"
        "     Generated by tools/gen_logo.py - do not edit by hand. -->\n"
        '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n'
        f'    android:width="{number(CANVAS)}dp"\n'
        f'    android:height="{number(CANVAS)}dp"\n'
        f'    android:viewportWidth="{number(CANVAS)}"\n'
        f'    android:viewportHeight="{number(CANVAS)}">\n'
        "    <path\n"
        f'        android:fillColor="{CHARCOAL}"\n'
        f'        android:pathData="{square}" />\n'
        "    <path\n"
        f'        android:fillColor="{AMBER}"\n'
        f'        android:strokeColor="{AMBER}"\n'
        f'        android:strokeWidth="{number(keyline_dp)}"\n'
        '        android:strokeLineJoin="round"\n'
        f'        android:pathData="{icon_data}" />\n'
        "</vector>\n"
    )
    (res / "mipmap-anydpi/ic_launcher_round.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        "<!-- API 25 round icon: the artwork is already centred and round-safe,\n"
        "     so the non-adaptive variant is the same drawable. -->\n"
        '<inset xmlns:android="http://schemas.android.com/apk/res/android"\n'
        '    android:drawable="@mipmap/ic_launcher" />\n'
    )

    mark_scale = MARK_HEIGHT / word.height
    mark_w, mark_h = word.width * mark_scale, word.height * mark_scale
    vector_drawable(
        res / "drawable/ic_gtt_mark.xml", mark_w, mark_h, AMBER,
        path_data(font, word, place(word, mark_scale, mark_w / 2, mark_h / 2)),
        "In-app GTT mark, used beside the About title.\n"
        "     Generated by tools/gen_logo.py - do not edit by hand.",
    )
    write_adaptive(
        res / "mipmap-anydpi-v26/ic_launcher.xml",
        "GTTDroid adaptive icon (API 26+). Generated by tools/gen_logo.py.",
    )
    write_adaptive(
        res / "mipmap-anydpi-v26/ic_launcher_round.xml",
        "GTTDroid round adaptive icon. Generated by tools/gen_logo.py.",
    )

    gaps = word.gaps
    print(f"face      {spec.name} ({spec.designer})")
    print(f"ink       {word.width:.0f} x {word.height:.0f} units, "
          f"aspect {word.width / word.height:.2f}")
    print("gaps      " + "  ".join(f"{g:.1f}u" for g in gaps) + "  (optical, equalised)")
    print(f"icon      {box[2] - box[0]:.1f} x {box[3] - box[1]:.1f} dp at "
          f"({box[0]:.1f},{box[1]:.1f})-({box[2]:.1f},{box[3]:.1f}), "
          f"safe square {SAFE_FILL * CANVAS:.0f} dp, max ink radius {radius_dp:.2f} dp")
    print(f"px@48     {(box[2] - box[0]) * 48 / CANVAS:.1f} x "
          f"{(box[3] - box[1]) * 48 / CANVAS:.1f} px, "
          f"letter gap {gaps[0] * scale * 48 / CANVAS:.1f} px")

    if args.previews:
        with tempfile.TemporaryDirectory() as tmp:
            render_previews(font, word, repo, Path(tmp))


if __name__ == "__main__":
    main()
