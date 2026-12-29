# app-android (M3 — placeholder)

Kotlin + Jetpack Compose front end for GTTDroid.

Planned scope:

* browse and patch `.obb` archives with `gtt-core`'s `zip_obb` module;
* pack/unpack `.osw` audio archives with the `osw` module;
* JNI bridge that hands `gtt-core` a `gtt_stream` backed by SAF or Shizuku file
  descriptors instead of raw paths (no filesystem permission workarounds);
* low-memory UI: no archive is ever fully loaded, progress is reported from the
  streaming loops.

Nothing here is implemented yet. See `gtt-core/include/gtt/gtt_io.h` for the
stream contract the JNI bridge will implement.
