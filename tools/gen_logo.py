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

The font (Pirata One, SIL OFL 1.1) is downloaded into `build/logo/`, pinned by
commit and SHA-256, and never committed: only the outlines it produced are
checked in. Attribution and the exact upstream source live in `THIRD_PARTY.md`.

Geometry the script enforces and fails on:

* letters are placed with a constant *optical ink gap*, not the font's side
  bearings - blackletter capitals sit almost flush, which is how `GTT` fuses
  into an unreadable picket fence at 48 px;
* the launcher artwork stays inside the 66 dp adaptive-icon safe circle
  (radius 33 dp of the 108 dp canvas), so a circular mask clips nothing, not
  even the corner of a `T` crossbar;
* every emitted path stays inside its declared viewport.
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

REPO = Path(__file__).resolve().parent.parent

# The four colours the app already uses (app-android/ui/theme/Theme.kt and
# res/values/colors.xml). Nothing here invents a new brand colour.
CHARCOAL = "#0E1116"   # darkColorScheme.background, the icon background
AMBER = "#FFB74D"      # darkColorScheme.primary, the wordmark fill
INK = "#0B0D11"        # one step under charcoal: keyline for light backgrounds


@dataclass(frozen=True)
class FontSpec:
    """A pinned OFL font: immutable commit URL plus the hash of the bytes."""

    name: str
    designer: str
    url: str
    sha256: str
    ofl_url: str


# google/fonts @ 90abd17b4f97671435798b6147b698aa9087612f, ofl/pirataone/
_PIRATA_COMMIT = "90abd17b4f97671435798b6147b698aa9087612f"
_FONTS = f"https://raw.githubusercontent.com/google/fonts/{_PIRATA_COMMIT}/ofl/pirataone"

PIRATA = FontSpec(
    name="Pirata One",
    designer="Rodrigo Fuenzalida and Nicolas Massi",
    url=f"{_FONTS}/PirataOne-Regular.ttf",
    sha256="5347a2e155589ecf667d4b766613c8ee003edde9f83717fd24c09599a4b1ecc0",
    ofl_url=f"{_FONTS}/OFL.txt",
)

# Intrinsic sizes. The README wordmark is drawn 200 px tall (334 px wide); the
# in-app mark is a 24 dp-tall wordmark beside the About title.
LOGO_HEIGHT = 200.0
MARK_HEIGHT = 24.0

# Launcher geometry. 108 dp canvas, 66 dp safe circle centred on it.
CANVAS = 108.0
SAFE_RADIUS = 33.0
SAFE_MARGIN = 0.5      # keep half a dp clear of the safe circle itself

# Extra air (as a multiple of the tracking) where two *different* letters meet.
BIAS = 1.25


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
    target = cache / Path(spec.url).name
    if target.is_file() and sha256(target) == spec.sha256:
        return target
    cache.mkdir(parents=True, exist_ok=True)
    print(f"downloading {spec.name} -> {target}")
    with urllib.request.urlopen(spec.url, timeout=60) as response:
        data = response.read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != spec.sha256:
        sys.exit(f"{spec.name}: sha256 {digest} != pinned {spec.sha256}")
    target.write_bytes(data)
    return target


def layout(font_path: Path, text: str, tracking: float) -> Layout:
    """Place `text` with one constant visual ink gap of `tracking * cap height`.

    The gap is measured row by row (`closest_approach`), so it is the distance
    the eye sees at the tightest row - a `T` crossbar reaching left under the
    previous letter is what sets it, not the glyph's bounding box.
    """
    font = TTFont(font_path)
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
        # Two different letters meet point to point here (G's beak against T's
        # crossbar tip), which reads tighter than two flat T bars a `bias` wider
        # apart; repeating letters keep the plain gap.
        target = tracking * cap * (BIAS if text[i] != text[i + 1] else 1.0)
        left = offset_points(local_ink[i], cursor_of(placed, i) + extra[i])
        right = offset_points(local_ink[i + 1], cursor_of(placed, i + 1) + extra[i + 1])
        natural = closest_approach(left, right, cap)
        if natural < target:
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


def path_data(font_path: Path, word: Layout, transform: Transform) -> str:
    """All three glyphs as one SVG/VectorDrawable path, already transformed."""
    glyph_set = TTFont(font_path).getGlyphSet()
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
PATH_COMMANDS = set("MLHVQZ")


class _SilentPen:
    """Swallows the commands of a re-parsed path; the point is that it parses."""

    def _accept(self, *args, **kwargs):
        pass

    moveTo = lineTo = curveTo = qCurveTo = closePath = endPath = addComponent = \
        _accept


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
                    comment: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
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
        f'        android:pathData="{data}" />\n'
        "</vector>\n"
    )


def write_wordmark_svg(path: Path, font_path: Path, word: Layout, height_px: float,
                       pad_ratio: float = 0.10) -> None:
    """Transparent wordmark that reads on both GitHub themes.

    Amber on white is a 1.9:1 hairline, so a charcoal keyline of half the fill's
    weight is drawn *under* the amber: on light backgrounds the silhouette gains
    an edge, on dark ones the amber stays pure. Two flat paths, no filters.
    """
    scale = height_px / word.height
    box_w = word.width * scale
    box_h = word.height * scale
    pad = pad_ratio * box_h
    width = box_w + 2 * pad
    height = box_h + 2 * pad
    data = path_data(font_path, word, place(word, scale, width / 2, height / 2))
    keyline = 0.008 * box_h
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        "<!-- GTTDroid wordmark. Generated by tools/gen_logo.py from Pirata One\n"
        "     (SIL OFL 1.1); see THIRD_PARTY.md. Do not edit by hand. -->\n"
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{number(width)}" '
        f'height="{number(height)}" viewBox="0 0 {number(width)} {number(height)}"\n'
        '     role="img" aria-label="GTTDroid">\n'
        f'  <path fill="none" stroke="{INK}" stroke-width="{number(keyline * 2)}" '
        f'stroke-linejoin="round" d="{data}" />\n'
        f'  <path fill="{AMBER}" d="{data}" />\n'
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


def preview_icon_svg(path: Path, font_path: Path, word: Layout, scale: float,
                     size: int) -> None:
    """Background + foreground composed, for the PNG previews only."""
    data = path_data(font_path, word, place(word, scale, CANVAS / 2, CANVAS / 2))
    path.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" '
        f'viewBox="0 0 {number(CANVAS)} {number(CANVAS)}">'
        f'<rect width="{number(CANVAS)}" height="{number(CANVAS)}" fill="{CHARCOAL}"/>'
        f'<path fill="{AMBER}" d="{data}"/></svg>'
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


def render_previews(font_path: Path, word: Layout, scale: float, repo: Path,
                    tmp: Path) -> None:
    """Rasterise the icon at 512 and 48 px under both masks, plus a contact sheet."""
    from PIL import Image

    if shutil.which("rsvg-convert") is None:
        print("rsvg-convert not found: skipping previews (apt install librsvg2-bin)")
        return
    icon = tmp / "icon.svg"
    out = repo / "docs/assets"
    out.mkdir(parents=True, exist_ok=True)

    def render(size: int, kind: str):
        preview_icon_svg(icon, font_path, word, scale, size)
        png = tmp / f"icon-{size}.png"
        subprocess.run(
            ["rsvg-convert", "-w", str(size), "-h", str(size), str(icon), "-o", str(png)],
            check=True,
        )
        image = Image.open(png).convert("RGBA")
        image.putalpha(mask(kind, size))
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
    parser.add_argument("--font", type=Path, help="use this .ttf instead of the pinned one")
    parser.add_argument("--tracking", type=float, default=0.08,
                        help="ink gap between letters, as a fraction of cap height")
    parser.add_argument("--previews", action="store_true", help="render the PNG sheet")
    parser.add_argument("--repo", type=Path, default=REPO)
    args = parser.parse_args()

    repo = args.repo.resolve()
    res = repo / "app-android/app/src/main/res"
    font_path = ensure_font(PIRATA, args.font, repo / "build/logo")

    word = layout(font_path, "GTT", args.tracking)
    scale = (SAFE_RADIUS - SAFE_MARGIN) / max_radius(word)
    transform = place(word, scale, CANVAS / 2, CANVAS / 2)
    box = box_of(word, transform)
    if min(box[0], box[1]) < 0 or max(box[2], box[3]) > CANVAS:
        sys.exit(f"launcher artwork leaves the canvas: {box}")
    radius_dp = max_radius(word) * scale
    if radius_dp > SAFE_RADIUS:
        sys.exit(f"launcher artwork leaves the safe circle: r={radius_dp:.2f}dp")

    icon_data = path_data(font_path, word, transform)
    check_path(icon_data, "ic_launcher_foreground")
    square = f"M0,0h{number(CANVAS)}v{number(CANVAS)}h-{number(CANVAS)}z"

    write_wordmark_svg(repo / "docs/assets/gtt_logo.svg", font_path, word, LOGO_HEIGHT)
    vector_drawable(
        res / "drawable/ic_launcher_foreground.xml", CANVAS, CANVAS, AMBER, icon_data,
        "GTTDroid launcher foreground: the GTT wordmark, flat amber, inside the\n"
        "     66 dp safe circle. Generated by tools/gen_logo.py - do not edit by hand.",
    )
    vector_drawable(
        res / "drawable/ic_launcher_monochrome.xml", CANVAS, CANVAS, "#FFFFFF", icon_data,
        "GTTDroid themed-icon layer (Android 13+): one colour, the system tints it.\n"
        "     Generated by tools/gen_logo.py - do not edit by hand.",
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
        path_data(font_path, word, place(word, mark_scale, mark_w / 2, mark_h / 2)),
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
    print(f"font      {PIRATA.name} ({PIRATA.designer})")
    print(f"ink       {word.width:.0f} x {word.height:.0f} units, "
          f"aspect {word.width / word.height:.2f}")
    print("gaps      " + "  ".join(f"{g:.1f}u" for g in gaps) + "  (optical, equalised)")
    print(f"icon      {box[2] - box[0]:.1f} x {box[3] - box[1]:.1f} dp at "
          f"({box[0]:.1f},{box[1]:.1f})-({box[2]:.1f},{box[3]:.1f}), "
          f"max ink radius {radius_dp:.2f} / {SAFE_RADIUS:.0f} dp")
    print(f"px@48     {(box[2] - box[0]) * 48 / CANVAS:.1f} x "
          f"{(box[3] - box[1]) * 48 / CANVAS:.1f} px, "
          f"letter gap {gaps[0] * scale * 48 / CANVAS:.1f} px")

    if args.previews:
        with tempfile.TemporaryDirectory() as tmp:
            render_previews(font_path, word, scale, repo, Path(tmp))


if __name__ == "__main__":
    main()
