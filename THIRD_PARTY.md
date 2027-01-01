# Third-party notices

GTTDroid is GPL-3.0-or-later. Everything below is either vendored source or a
licence obligation attached to artwork; nothing here is downloaded at build
time except the font used to *regenerate* the logo, which is never shipped.

## Artwork: the `GTT` wordmark and launcher icon

The wordmark (`docs/assets/gtt_logo.svg`), the adaptive-icon layers
(`app-android/app/src/main/res/drawable/ic_launcher_*.xml`), the API 24-25
fallback (`mipmap-anydpi/ic_launcher.xml`) and the in-app mark
(`drawable/ic_gtt_mark.xml`) are vector outlines taken from one typeface:

| Field | Value |
| --- | --- |
| Font | **Pirata One**, Regular |
| Designer | Rodrigo Fuenzalida and Nicolas Massi |
| Licence | SIL Open Font License 1.1 (OFL) — Copyright © 2012 the authors, with Reserved Font Name "Pirata" |
| Upstream | <https://github.com/google/fonts/tree/90abd17b4f97671435798b6147b698aa9087612f/ofl/pirataone> |
| Pinned file | `PirataOne-Regular.ttf` @ commit `90abd17b4f97671435798b6147b698aa9087612f`, SHA-256 `5347a2e155589ecf667d4b766613c8ee003edde9f83717fd24c09599a4b1ecc0` |
| Licence text | <https://raw.githubusercontent.com/google/fonts/90abd17b4f97671435798b6147b698aa9087612f/ofl/pirataone/OFL.txt> |
| How it is used | `tools/gen_logo.py` converts the `G`, `T` glyph outlines to paths via `fontTools` |

OFL compliance notes:

* **No font software is distributed.** The repository contains outlines only
  (path data inside SVG and `VectorDrawable` XML). The `.ttf` is downloaded into
  `build/logo/` when the generator runs and is not committed or packaged in the
  APK, so OFL §1's conditions on redistribution of Font Software do not apply to
  the app or the repository.
* The wordmark is a logo derived from the glyphs. It is **not** the Reserved
  Font Name "Pirata" being reused for modified font software: nothing here is a
  font, and none of the artwork is named after or presented as the typeface.
* Attribution is kept here and in the file header of every generated asset, as
  the OFL asks. The full OFL text is the upstream `OFL.txt` linked above.
* Pirata One is OFL-1.1, which is GPL-compatible for this use (the OFL requires
  that derived *font software* stay under the OFL; artwork traced from glyphs is
  used here under the GPL-3.0-or-later that covers the rest of the project, with
  the attribution above retained in full).

Why this typeface: of the three OFL blackletter candidates (`UnifrakturMaguntia`,
`UnifrakturCook`, `Pirata One`) only Pirata One keeps its uppercase `G` and `T`
unambiguous at 48 px — the two Unifraktur faces turn `GTT` into `GBB`/`BJJ` at
launcher size. The comparison and the geometry checks live in `tools/gen_logo.py`.

## Code vendored in `gtt-core`

minimp3 (CC0-1.0) and shine (LGPL-2.0-or-later), both unmodified and used only by
the audio converter. Versions, upstream commits and the licence-compatibility
argument are in [`gtt-core/third_party/NOTICE.md`](gtt-core/third_party/NOTICE.md).
`gtt-radio-plugin/aml` carries its own minimp3 copy for the same reason.
