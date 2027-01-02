#!/usr/bin/env python3
# GTTDroid - gtt-core
# Copyright (C) 2026 GTTDroid contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validates .osw / .osw.idx output with an independent parser.

The layout implemented here is the one documented in docs/OSW_FORMAT.md and
mirrored from gtasa-oswtool: uint32 count, then (uint32 offset, uint32 size,
uint16 name_len, name) records, little-endian, with the audio blobs
concatenated in the .osw.
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile


def run(cli, *args, expect_ok=True):
    proc = subprocess.run([cli, *args], capture_output=True, text=True)
    if expect_ok and proc.returncode != 0:
        raise SystemExit(
            "command failed: %s\nstdout:\n%s\nstderr:\n%s"
            % (" ".join(args), proc.stdout, proc.stderr)
        )
    return proc


FRAME_BYTES = 417  # 144 * 128000 / 44100, MPEG-1 Layer III


def mp3(mono=True, size=512):
    """Consecutive Layer III frames: a lone sync word is not audio."""
    header = bytes([0xFF, 0xFB, 0x90, 0xC0 if mono else 0x00])
    out = bytearray(size)
    for at in range(0, size - 3, FRAME_BYTES):
        out[at : at + 4] = header
    for at in range(size):
        if at % FRAME_BYTES >= 4:
            out[at] = (at * 7) & 0x7F
    return bytes(out)


def wav(mono=True, samples=64):
    channels = 1 if mono else 2
    data = bytes((i * 3) % 256 for i in range(samples * channels * 2))
    fmt = struct.pack(
        "<HHIIHH", 1, channels, 44100, 44100 * channels * 2, channels * 2, 16
    )
    return (
        b"RIFF"
        + struct.pack("<I", 36 + len(data))
        + b"WAVE"
        + b"fmt "
        + struct.pack("<I", len(fmt))
        + fmt
        + b"data"
        + struct.pack("<I", len(data))
        + data
    )


def parse_idx(path):
    with open(path, "rb") as fh:
        blob = fh.read()
    if len(blob) < 4:
        raise SystemExit("index is shorter than its header")
    (count,) = struct.unpack_from("<I", blob, 0)
    pos = 4
    entries = []
    while pos < len(blob):
        if pos + 10 > len(blob):
            raise SystemExit("truncated index record")
        offset, size, name_len = struct.unpack_from("<IIH", blob, pos)
        pos += 10
        if pos + name_len > len(blob):
            raise SystemExit("truncated index name")
        name = blob[pos : pos + name_len].decode("ascii")
        pos += name_len
        entries.append((offset, size, name))
    return count, entries, blob


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: verify_osw.py <path-to-gtt-cli>")
    cli = sys.argv[1]
    tmp = tempfile.mkdtemp(prefix="gtt-osw-")
    try:
        src = os.path.join(tmp, "GENRL")
        os.makedirs(os.path.join(src, "sub"))
        files = {
            "sound_001.wav": wav(True),
            "sound_002.mp3": mp3(True),
            "sub/track_004.mp3": mp3(True),
            "track_003.mp3": mp3(False),
        }
        for rel, data in files.items():
            full = os.path.join(src, rel)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "wb") as fh:
                fh.write(data)
        with open(os.path.join(src, "notes.txt"), "w") as fh:
            fh.write("not audio")

        osw = os.path.join(tmp, "GENRL.osw")
        idx = osw + ".idx"
        proc = run(cli, "osw", "pack", src, osw)
        # The stereo track must be reported, packing still succeeds.
        if "not mono" not in proc.stderr:
            raise SystemExit("expected a mono warning for track_003.mp3")

        count, entries, raw_idx = parse_idx(idx)
        names = [name for _, _, name in entries]
        if count != len(entries):
            raise SystemExit("declared count %d != %d records"
                             % (count, len(entries)))
        if names != sorted(names):
            raise SystemExit("index is not deterministically sorted: %r" % names)
        if "notes.txt" in names:
            raise SystemExit("non-audio file was packed")

        with open(osw, "rb") as fh:
            osw_blob = fh.read()
        expected_offset = 0
        for offset, size, name in entries:
            if offset != expected_offset:
                raise SystemExit(
                    "entry %s starts at %d, expected %d"
                    % (name, offset, expected_offset)
                )
            if osw_blob[offset : offset + size] != files[name]:
                raise SystemExit("payload mismatch for %s" % name)
            expected_offset += size
        if expected_offset != len(osw_blob):
            raise SystemExit(".osw has trailing or missing bytes")

        info = run(cli, "osw", "info", osw, idx).stdout
        if "concatenated" not in info or "parsed:   4 entries" not in info:
            raise SystemExit("unexpected osw info output:\n%s" % info)

        listing = run(cli, "osw", "list", osw, idx).stdout
        for name in names:
            if name not in listing:
                raise SystemExit("listing is missing %s" % name)

        out = os.path.join(tmp, "out")
        run(cli, "osw", "unpack", osw, idx, out)
        for name, data in files.items():
            with open(os.path.join(out, name), "rb") as fh:
                if fh.read() != data:
                    raise SystemExit("unpacked %s does not match" % name)

        # Overwriting requires --force.
        proc = run(cli, "osw", "unpack", osw, idx, out, expect_ok=False)
        if proc.returncode == 0 or "GTT_ERR_EXISTS" not in proc.stderr:
            raise SystemExit("second unpack should fail with GTT_ERR_EXISTS")
        run(cli, "osw", "unpack", "--force", osw, idx, out)

        # Empty directory: valid archive with zero entries.
        empty = os.path.join(tmp, "empty")
        os.makedirs(empty)
        empty_osw = os.path.join(tmp, "EMPTY.osw")
        run(cli, "osw", "pack", empty, empty_osw)
        count, entries, raw_idx = parse_idx(empty_osw + ".idx")
        if count != 0 or entries or raw_idx != b"\x00\x00\x00\x00":
            raise SystemExit("empty archive index is not a zero count")

        print("verify_osw: OK")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
