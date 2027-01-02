# minimp3 (vendored)

CC0 1.0 single-header MP3 decoder by lieff:
<https://github.com/lieff/minimp3>, commit
`928adbca79502dbeb4cd6dc8194c31c36228e221` (2026-12-28).

* `minimp3.h` — unmodified upstream header.
* `LICENSE` — CC0 1.0 Universal (public domain dedication), so it can be
  combined with this project's GPL-3.0-or-later licensing.

The implementation is instantiated exactly once, in `src/audio/gtt_convert.c`
(`#define MINIMP3_IMPLEMENTATION`), and only there; `gtt_core` therefore holds
one decoder, not one per translation unit.

`gtt-radio-plugin/aml/third_party/minimp3` keeps its own copy on purpose: the
AML plugin is ndk-build based and must stay copyable into an AML tree without
dragging `gtt-core` along. Both copies are byte identical.
