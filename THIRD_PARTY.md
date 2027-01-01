# Third-party notices

GTTDroid is GPL-3.0-or-later. Everything below is either vendored source or a
licence obligation attached to artwork; nothing here is downloaded at build
time except the fonts used to *generate* the logo, which are never shipped.

## Artwork: the `GTT` wordmark and launcher icon

The wordmark (`docs/assets/gtt_logo.svg`), the adaptive-icon layers
(`app-android/app/src/main/res/drawable/ic_launcher_*.xml`), the API 24-25
fallback (`mipmap-anydpi/ic_launcher.xml`) and the in-app mark
(`drawable/ic_gtt_mark.xml`) are vector outlines taken from one typeface:

| Field | Value |
| --- | --- |
| Font | **Chomsky** |
| Designer | Fredrick R. Brennan |
| Licence | SIL Open Font License 1.1 (OFL) |
| Upstream | <https://github.com/ctrctrlv/chomsky> |
| Pinned file | `Chomsky.otf` @ commit `d95586adf7b90e50995e68cf4fe04ea1cd6f257d`, SHA-256 `7b1767776b6653a31dfa510ca2927d3f1cd38b17c026515acfe510bb8789cefa` |
| Licence text | <https://raw.githubusercontent.com/ctrctrlv/chomsky/d95586adf7b90e50995e68cf4fe04ea1cd6f257d/LICENSE.txt> |
| How it is used | `tools/gen_logo.py` converts the `G`, `T` glyph outlines to paths via `fontTools` |

OFL compliance notes:

* **No font software is distributed.** The repository contains outlines only
  (path data inside SVG and `VectorDrawable` XML). The `.ttf` is downloaded into
  `build/logo/` when the generator runs and is not committed or packaged in the
  APK, so OFL §1's conditions on redistribution of Font Software do not apply to
  the app or the repository.
* The wordmark is a logo derived from the glyphs, not modified font software:
  nothing here is a font, and none of the artwork is named after the typeface.
* Attribution is kept here and in the file header of every generated asset, as
  the OFL asks. The full OFL text is the upstream `OFL.txt` linked above.
* Chomsky is OFL-1.1, which is GPL-compatible for this use (the OFL requires
  that derived *font software* stay under the OFL; artwork traced from glyphs is
  used here under the GPL-3.0-or-later that covers the rest of the project, with
  the attribution above retained in full).

### The four candidates

`tools/gen_logo.py` pins four SIL OFL blackletter faces and redraws every asset
with any of them in one command:

| `--face` | Font | Weight | Notes |
| --- | --- | --- | --- |
| `chomsky` | Chomsky (Fredrick R. Brennan) | 400, high contrast | **current**: the authentic Old English face the brief asks for; its hairlines are fattened by a 1.2% same-colour stroke so they survive 48 dp |
| `unifrakturcook` | UnifrakturCook Bold (J. 'mach' Wust) | 700, uniform | heaviest of the four; the `T` arms curl into the next letter |
| `unifrakturmaguntia` | UnifrakturMaguntia (J. 'mach' Wust) | 400 | reads `GSS` at small sizes |
| `grenzegotisch` | Grenze Gotisch Black (Omnibus-Type, wght 900) | 900 | very heavy, but the letters merge into one band |

```
tools/gen_logo.py --compare              # docs/assets/gtt_logo_candidates.png
tools/gen_logo.py --face chomsky         # switch every generated file at once
```

`docs/assets/gtt_logo_candidates.png` is that sheet: each face in amber on
charcoal, white on charcoal, and as a 48 dp icon under a circular and a
squircle mask.

## Code vendored in `gtt-core`

minimp3 (CC0-1.0) and shine (LGPL-2.0-or-later), both unmodified and used only by
the audio converter. Versions, upstream commits and the licence-compatibility
argument are in [`gtt-core/third_party/NOTICE.md`](gtt-core/third_party/NOTICE.md).
`gtt-radio-plugin/aml` carries its own minimp3 copy for the same reason.
