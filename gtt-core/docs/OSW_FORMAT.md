# `.osw` / `.osw.idx` binary format

Status: **verified** against the MIT-licensed reference implementation
[`santiago046/gtasa-oswtool`](https://github.com/santiago046/gtasa-oswtool)
(commit `b0b313a`), file `gtasa_oswtool/utils.py`. Every field below is taken
from that code; nothing is guessed.

## Files

GTA: San Andreas Mobile keeps streamed audio in `<NAME>.osw` with a companion
index `<NAME>.osw.idx`. The pair is written by the game and can be replaced by
mods (radio stations, cutscene audio, SFX banks).

## `.osw.idx`

Little-endian throughout, no header magic, no padding, no alignment.

```
offset  size  type      field
0       4     uint32    entry_count
4       10    record    first entry
...     ...   ...       remaining entries back to back
```

Each record:

```
offset  size  type      field
0       4     uint32    payload_offset   absolute byte offset inside the .osw
4       4     uint32    payload_size     payload length in bytes
8       2     uint16    name_len         length of name in bytes (no NUL)
10      name_len  char  name             ASCII, "/"-separated relative path
```

Evidence: `utils.py:49` writes a zero placeholder for the count,
`utils.py:58-63` packs `("<IIH", osw_file.tell(), size, len(name))`,
`utils.py:65` appends the name bytes, `utils.py:70-73` seeks back to offset 0
and writes the final count. The reader (`utils.py:92-104`) reads `uint32`, then
loops over `uint32 + uint32 + uint16` records.

Consequences of this layout:

* The largest representable `.osw` is 4 GiB - 1 and each payload is limited to
  4 GiB - 1 (both fields are 32 bit).
* Names are byte strings; the reference decodes them as ASCII. gtt-core writes
  the relative path with `/` separators on every platform.
* `entry_count` is advisory. The reference prints a warning when it disagrees
  with the number of records it could parse (`utils.py:117-121`) and otherwise
  keeps going; gtt-core does the same and exposes both numbers
  (`gtt_osw_declared_count()` and `gtt_osw_count()`).

## `.osw`

### Concatenated layout (what oswtool writes)

The `.osw` is nothing but the payloads back to back, starting at offset 0. The
offsets in the `.idx` are absolute file offsets. `utils.py:51-67` writes
`osw_file.tell()` before copying each file and then copies the raw bytes, so
there is no header, no terminator and no padding.

gtt-core's packer produces exactly this layout.

### STORE-ZIP layout (what the game ships)

Retail `.osw` files are ordinary ZIP archives whose entries are stored
uncompressed (`method == 0`); the `.idx` offsets point at the entry payloads.
The reference tool never parses ZIP structures itself, it simply seeks to the
recorded offset and reads `payload_size` bytes, which works because the payloads
are STORE-ed. gtt-core supports both:

* if the `.osw` contains an End Of Central Directory record, it is opened as a
  ZIP32 archive and the payload location/CRC are taken from the Central
  Directory; the `.idx` supplies the ordering and names when it exists;
* otherwise the `.idx` offsets are used directly.

The vanilla archives copied out of `main.*.obb` ship **without** an
`.osw.idx`: only `<CODE>.osw` is in the OBB, and the game writes the index the
first time it unpacks. `gtt_osw_open_zip()` therefore opens such an archive
with `idx == NULL` and takes names, offsets, sizes and CRCs straight from the
ZIP central directory (`gtt-cli osw list <file.osw>` does the same).

Only STORE entries are readable/extractable this way. Deflated `.osw` archives
are rejected with `GTT_ERR_COMPRESSED`.

## Packing rules enforced/validated by `gtt_osw_pack_dir`

The game is picky about file names and channel counts. gtt-core does not invent
rules; it mirrors what oswtool and the game accept and warns about the rest:

| Rule | Behaviour |
|---|---|
| File names start with `sound_` or `track_` | With `game_file_filter` (default, matching oswtool's `_list_audio_files`) other files are skipped. `--all` / `game_file_filter = 0` packs everything. |
| Extensions `.mp3` / `.wav` | Selected by `allow_mp3` / `allow_wav`. |
| Mono only | A non-mono MP3/WAV is packed but reported as a warning. |
| WAV only for SFX | WAV files that do not start with `sound_` are flagged. |
| No ID3v2 tag | An ID3v2 tag is reported as a warning; the game expects raw frames. |

Audio headers are inspected with a 4 KiB prefix (`src/osw/gtt_audio.c`), never
by loading the file.

Ordering is deterministic: relative paths are sorted byte-wise (`strcmp`
order) before packing. Note that oswtool sorts per directory (files of a
directory first, then its sub-directories); the two orders only differ when a
directory name sorts before a sibling file name. Nothing in the format requires
a specific order, and the game looks entries up by name.

## Validation performed on read

* `name_len` must be 1..4096 (`GTT_OSW_NAME_MAX`).
* Names are rejected when empty, absolute, containing `..`, a drive letter or a
  backslash (`GTT_ERR_NAME`), which also protects `gtt_osw_unpack` from path
  traversal.
* `offset + size` must lie inside the `.osw` (`GTT_ERR_RANGE`).
* Truncated record headers or names yield `GTT_ERR_TRUNCATED`.
* STORE-ZIP payloads are CRC-checked while extracting (`GTT_ERR_CRC`).

## MP3 payload hygiene (ID3v2 / ID3v1)

The game plays bare MPEG frames. A leading ID3v2 tag makes it start decoding in
the tag, and a trailing ID3v1 tag adds 128 bytes of junk, so the packer strips
both by default (`gtt_osw_pack_options.strip_id3`, `--strip-id3` /
`--no-strip-id3` on the CLI):

* ID3v2: `"ID3"` + version + revision + flags + synchsafe size; the 10 byte
  header plus `size` bytes of body are skipped, plus a 10 byte footer when flag
  `0x10` is set. Every size byte must have bit 7 clear; a size beyond the file
  is reported as `GTT_ERR_FORMAT` and the file is packed untouched with a
  warning.
* ID3v1: the last 128 bytes when they start with `"TAG"`. A `"TAG+"` block of
  227 bytes directly in front of it is dropped as well.

Only the headers are read (`src/osw/gtt_id3.c`); audio is copied with the usual
64 KiB streaming buffer, so memory use does not depend on the file size. The
`.idx` record then stores the stripped length, and the MP3 probe runs again on
the payload that actually gets packed, which is why a correctly tagged MP3 no
longer produces a false "no MP3 frame" warning.

## Slot-preserving station rebuild

`gtt_osw_rebuild()` (CLI: `gtt-cli osw apply`) writes a new station archive from
an existing one: every entry whose size is at least `replace_min_size` (default
800 KiB) is replaced round-robin by the tracks of a folder, while smaller
entries -- DJ speech, jingles, station idents -- are copied byte for byte. The
entry count and names stay identical, so the game's slot layout is preserved.
The output is the concatenated layout with a freshly built `.osw.idx`.

Details that matter when the result is dropped into
`Android/data/com.rockstargames.gtasa/files/audio/STREAMS`:

* the source may be a STORE-ZIP `.osw` with no `.idx` at all (vanilla OBB
  copy), or the game's concatenated pair; both are accepted;
* replacement is round-robin in directory order, so N tracks fill N slots and
  then repeat; nothing is duplicated when the folder holds fewer tracks than
  slots -- the first tracks are reused, which keeps every slot playable;
* **slots share payloads** (`dedupe_tracks`, default on): a track written for
  one slot is not written again when a later slot reuses it. Both entries carry
  the same `(offset, size)` in the `.idx`. This is what keeps a station built
  from one 53 MB compilation at ~53 MB instead of ~860 MB (16 slots x 53 MB),
  which is the difference between fitting on a 1,4 GB-free phone and filling
  its storage. A reader must therefore never assume offsets are ascending or
  unique -- the format itself is a plain `(offset, size)` table, so this is
  legal, and both gtt-core and the game read entries by offset;
* `gtt_osw_rebuild_estimate_bytes()` (CLI: `gtt-cli osw estimate`) returns the
  exact `osw_bytes`, `idx_bytes`, `replaced` and `entries` the rebuild will
  produce, reading only track headers. The app shows that as
  `~68 MB needed - 1.4 GB free` before writing anything;
* `strip_id3` defaults to **on**: ID3v2 (header + frames + optional footer) and
  the 128-byte ID3v1 tail are removed before the payload is written, so tagged
  MP3s from music libraries play correctly in the game;
* the archive is streamed: nothing larger than the 64 KiB copy buffer plus one
  track header is held in memory, which is what makes the 53,6 MB / 1,4 GB-free
  phone case work;
* the source can be read straight out of `main.*.obb`: open the OBB, find the
  entry with `gtt_zip_find_station()` (case- and separator-insensitive, tries
  `audio/streams/<code>.osw`, then `streams/<code>.osw`, then a root-level
  `<code>.osw`), wrap `(data_offset, size)` in `gtt_stream_window_open()` and
  hand that window to `gtt_osw_open_zip()`. No temporary copy of the station is
  ever written;
* with `--strip-id3` the `.idx` size is the *stripped* length, so the game never
  sees the tag bytes;
* the CLI prints one `info: slot <name> <- <track> (<n> bytes)` line per
  replaced slot and a final `applied ... (N of M slots replaced)`; the JNI
  bridge returns the same counters as `replaced=`, `entries=` and `bytes=`,
  which the Android app shows on the success card.

## Slot audio format (what the game plays a slot at)

The game decodes each slot with the MPEG frame header it finds there: a slot is
not "32 kHz mono because the code says so", it plays at exactly the sample rate
and channel count of its own frames. Drop a 44.1 kHz stereo track into a 32 kHz
mono slot and it plays slow and pitched down -- the classic "my custom radio
sounds like a remix" bug.

`gtt_osw_detect_profile()` (CLI: `gtt-cli osw profile`) reads the first bytes of
every entry at or above the same `replace_min_size`, parses the MPEG frame
header (MPEG-1/2/2.5 Layer III, skipping ID3v2), and reports the format the
majority of music slots use, plus how many slots agreed:

```text
found=1|rate=32000|channels=1|bitrate=64|slots=16|parsed=16|agree=16|name=...
```

`gtt_osw_rebuild()` uses that profile as its audio target when
`target_sample_rate` / `target_channels` are 0 (`--auto`, and the app's default):
every track whose format differs is decoded with minimp3, resampled
(windowed-sinc, per-track history carried between 64 KiB blocks) and re-encoded
with shine at the slot rate and channel count. Tracks already at the target
format are copied untouched (`--no-match` copies everything). A station whose
slots cannot be parsed falls back to 32 kHz mono, which is what the shipping
stations use. Forcing a format is possible for modded APKs (`--rate`,
`--channels`, `--bitrate`).

Conversion is why the estimate carries `approximate`: `osw_bytes` is exact when
every track is copied, but an encoded track's length depends on the encoder, so
the CLI and the JNI bridge both flag it (`approximate=1`) instead of pretending
to be byte exact.

## Tooling used to verify this document

```sh
git clone https://github.com/santiago046/gtasa-oswtool /tmp/ref-oswtool
sed -n '40,125p' /tmp/ref-oswtool/gtasa_oswtool/utils.py
```

`tests/verify_osw.py` re-implements this document in Python with `struct` and
checks gtt-cli's output against it, so the two descriptions cannot drift
silently.
