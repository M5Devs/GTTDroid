# shine (vendored)

Fixed-point MPEG-1 Layer III encoder, <https://github.com/toots/shine>,
version 1.1.1 (`COPYING` is the upstream license file, verbatim).

* Every `.c`/`.h` here is **unmodified upstream source**; nothing in this
  directory is patched, so refreshing to a newer tag is a straight copy.
* License: GNU Library General Public License version 2 **or (at your option)
  any later version** (LGPL-2.0-or-later, upstream README). Section 3 of the
  LGPL allows converting the work to the GPL, and section 13 accepts any later
  version published by the FSF, so linking it into this GPL-3.0-or-later
  library and shipping the combined binary under GPL-3.0 is permitted. The
  encoder stays a separate compilation unit (`gtt_core` links it, the public
  headers never include it), and its source is shipped with the project.

Only the plain C kernels are compiled; the x86/ARM/NEON kernels are unused, so
the encoder is portable to every Android ABI without hand-written intrinsics.
`src/audio/gtt_convert.c` drives it 1152 samples at a time, which is why a
53 MB track costs a few KB of RAM.
