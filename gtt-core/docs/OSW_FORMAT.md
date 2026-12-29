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
  Directory (the `.idx` is still required for the ordering and names);
* otherwise the `.idx` offsets are used directly.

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

## Tooling used to verify this document

```sh
git clone https://github.com/santiago046/gtasa-oswtool /tmp/ref-oswtool
sed -n '40,125p' /tmp/ref-oswtool/gtasa_oswtool/utils.py
```

`tests/verify_osw.py` re-implements this document in Python with `struct` and
checks gtt-cli's output against it, so the two descriptions cannot drift
silently.
