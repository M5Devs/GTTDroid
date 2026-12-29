# minimp3 (vendored)

CC0 1.0 single-header MP3 decoder by lieff:
<https://github.com/lieff/minimp3>, commit
`928adbca79502dbeb4cd6dc8194c31c36228e221` (2026-12-28).

* `minimp3.h` — unmodified upstream header.
* `LICENSE` — CC0 1.0 Universal (public domain dedication), which is
  compatible with this project's GPL-3.0-or-later licensing.

The implementation is instantiated exactly once, in
`aml/src/minimp3_impl.cpp` (`#define MINIMP3_IMPLEMENTATION`). Nothing else in
the tree defines that macro, so the decoder exists once in `libgttradio.so`.

Used by `aml/src/opensl_output.cpp`: one frame is decoded per OpenSL ES buffer
callback (max 1152 samples/channel, 4 rotating buffers ≈ 18 KB) so a 2-3 GB
device never holds a whole track in RAM.
