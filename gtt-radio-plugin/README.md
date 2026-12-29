# gtt-radio-plugin (M2 — placeholder)

Custom radio station plugin for GTA: San Andreas Mobile, written in C++ against
the AML (Android Mod Loader) plugin ABI.

Planned scope:

* register one or more custom radio stations at runtime;
* stream audio from `.osw` archives produced by `gtt-core`'s `osw pack`;
* expose the station list to the Android UI from `app-android`.

Nothing here is implemented yet. The M1 milestone only ships `gtt-core`; this
directory exists so the repository layout reflects the roadmap in the top-level
README.
