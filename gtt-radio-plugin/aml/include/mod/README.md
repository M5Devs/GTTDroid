# Vendored AndroidModLoader headers

These files are copied verbatim from
[RusJJ/AndroidModLoader](https://github.com/RusJJ/AndroidModLoader) at commit
`69451dcf99c00b25a666e40cebf990551bb6d145` (AML 1.5.0, `IAML_VER 01050000`).

| File | Purpose |
|---|---|
| `amlmod.h` | `MYMOD`, `NEEDGAME`, `ON_MOD_*` entry-point macros, `BYBIT`, `AML32`/`AML64` |
| `iaml.h` | the `IAML` interface (paths, symbols, hooks, dialogs, toasts) |
| `interface.h` | `GetInterface` / `RegisterInterface` (runtime `dlopen("libAML.so")`) |
| `iaudio.h` | the documented `IAudio` interface registered as `"AMLAudio"` |
| `logger.h`, `logger.cpp` | AML's logger; compiled into the mod as upstream's template does |
| `LICENSE.MIT` | upstream MIT license |

License: MIT, which is compatible with this repository's GPL-3.0-or-later.
The files are unmodified; `logger.cpp` is compiled with `-DDONT_USE_STB`
`-DDONT_IMPLEMENT_STB` so the bundled `stb_sprintf` copy is not needed.

Refresh with `../scripts/fetch_aml_headers.sh [commit]` (from `aml/`).
