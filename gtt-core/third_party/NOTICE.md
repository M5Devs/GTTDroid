# Third-party code inside `gtt-core`

Everything below is vendored **unmodified** and built into `gtt_core`. The rest
of the tree is GTTDroid's own code under GPL-3.0-or-later.

| Directory | Project | Version / commit | License | Used for |
| --- | --- | --- | --- | --- |
| `minimp3/` | [lieff/minimp3](https://github.com/lieff/minimp3) | `928adbca79502dbeb4cd6dc8194c31c36228e221` | CC0-1.0 | MP3 decoding when a track's format does not match the station slot |
| `shine/` | [toots/shine](https://github.com/toots/shine) | 1.1.1 | LGPL-2.0-or-later | MP3 encoding at the slot's sample rate and channel count |

Both licenses permit use in a GPL-3.0-or-later work: CC0 is a public domain
dedication, and LGPL-2.0-or-later can be converted to the GPL (LGPL §3) or
taken at a later version (LGPL §13). See each directory's `README.md` for the
details and for the rule that keeps the copies unmodified.

The AML radio plugin (`gtt-radio-plugin/aml`) is a separate build with its own
copy of `minimp3`; see the README there.
