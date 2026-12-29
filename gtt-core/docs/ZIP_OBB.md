# ZIP / OBB patcher

`src/zip_obb/` implements a surgical patcher for ZIP32 archives such as the
`.obb` expansion files shipped with the Android release of GTA: San Andreas.
"Expansion file" only means "a big ZIP"; the patcher does not care about the
OBB header conventions because OBB files are plain ZIP archives.

## Supported

* ZIP32, single disk, no comment limitations (the archive comment is preserved).
* Archives with a prepended stub (self-extractor/APK-signing style data): the
  offset base is derived from the EOCD, exactly like Python's `zipfile`.
* Listing every Central Directory entry: name, method, CRC-32, compressed and
  uncompressed size, absolute payload offset.
* In-place replacement of a **STORE** entry, from a stream of known size:
  * `new_size <= old_size`: the payload is overwritten, the Local File Header
    and the Central Directory record are patched. **The file length does not
    change.**
  * `new_size > old_size`: a fresh Local File Header + payload is written at the
    old Central Directory offset, then a rebuilt Central Directory and EOCD are
    written, and the file is truncated when the stream supports it.
* Streaming extraction with CRC verification.
* `compact`: rebuild into a new stream, dropping the dead payload bytes left by
  earlier in-place replacements. Works for any method (payloads are copied
  verbatim), so it also compacts deflated archives. The output stream must be
  empty and is truncated to the rebuilt length.
* Rewritten Local File Headers carry no extra field (any local extra data is
  dropped); Central Directory extra fields and comments are preserved
  verbatim.

## Deliberately rejected (clear error codes)

| Situation | Code |
|---|---|
| ZIP64 EOCD / locator / extra field | `GTT_ERR_ZIP64` |
| Multi-disk or spanned archive | `GTT_ERR_MULTI_DISK` |
| Encrypted entry (general purpose flag bit 0) | `GTT_ERR_ENCRYPTED` |
| Deflated (or any non-STORE) entry on in-place replace/extract | `GTT_ERR_COMPRESSED` |
| Missing entry | `GTT_ERR_NOT_FOUND` |
| Entry data beyond EOF, or CD past its EOCD | `GTT_ERR_TRUNCATED` / `GTT_ERR_RANGE` |
| Payload or offsets that do not fit 32 bits | `GTT_ERR_TOO_LARGE` |
| CRC mismatch on extract | `GTT_ERR_CRC` |

## Limits and memory use

* All loops use a single 64 KiB buffer (`GTT_DEFAULT_BUFFER_SIZE`). A
  replacement never loads the old or the new payload into RAM.
* The only structures held in memory are the Central Directory metadata: name,
  extra field and comment per entry (the same data Python's `zipfile` keeps).
* Rebuilding the Central Directory needs a buffer of its serialized size
  (`46 + name + extra + comment` per entry), typically a few hundred KiB.
* Files are limited to 4 GiB by the ZIP32 format itself.

## Crash safety

In-place patching writes into the archive directly; an interrupted process can
leave a damaged archive. That is the price of never needing free space equal to
the archive size. Use `compact` (which writes a separate output file) when a
crash-safe operation is required, and keep a backup of the original `.obb`.

When an archive grows, the new bytes are appended at the old Central Directory
offset and the file is truncated to the new end. Streams without `set_size`
(e.g. a plain file descriptor wrapper that cannot truncate) are still handled:
the stale EOCD signature is zeroed so a later backward scan finds the new
record, at the cost of leaving the old tail as garbage that `compact` can
reclaim.
