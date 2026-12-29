#!/usr/bin/env python3
# GTTDroid - gtt-core
# Copyright (C) 2026 GTTDroid contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Cross-checks gtt-cli's ZIP patcher against Python's zipfile module.

The archives used here are produced by zipfile, i.e. by an independent
implementation of the format, and every patched archive is validated by
zipfile again (CRC + structure).
"""

import os
import shutil
import subprocess
import sys
import tempfile
import zipfile


def run(cli, *args, expect_ok=True):
    proc = subprocess.run([cli, *args], capture_output=True, text=True)
    if expect_ok and proc.returncode != 0:
        raise SystemExit(
            "command failed: %s\nstdout:\n%s\nstderr:\n%s"
            % (" ".join(args), proc.stdout, proc.stderr)
        )
    return proc


def read_zip(path):
    with zipfile.ZipFile(path) as zf:
        bad = zf.testzip()
        if bad is not None:
            raise SystemExit("zipfile reported a corrupt entry: %s" % bad)
        return {info.filename: zf.read(info.filename) for info in zf.infolist()}


def make_zip(path):
    payload = {
        "alpha.bin": bytes((i * 3) % 256 for i in range(1000)),
        "dir/beta.bin": bytes((i * 5 + 1) % 256 for i in range(2000)),
        "gamma.bin": bytes((i * 7 + 2) % 256 for i in range(3000)),
    }
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as zf:
        for name, blob in payload.items():
            zf.writestr(name, blob)
    return payload


def write_file(path, data):
    with open(path, "wb") as fh:
        fh.write(data)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: verify_zip.py <path-to-gtt-cli>")
    cli = sys.argv[1]
    tmp = tempfile.mkdtemp(prefix="gtt-zip-")
    try:
        obb = os.path.join(tmp, "assets.obb")
        original = make_zip(obb)
        original_size = os.path.getsize(obb)

        small = bytes((i * 11 + 3) % 256 for i in range(500))
        big = bytes((i * 13 + 5) % 256 for i in range(9000))
        small_path = os.path.join(tmp, "small.bin")
        big_path = os.path.join(tmp, "big.bin")
        write_file(small_path, small)
        write_file(big_path, big)

        # 1. Smaller replacement: in place, archive length unchanged.
        run(cli, "zip", "replace", obb, "dir/beta.bin", small_path)
        if os.path.getsize(obb) != original_size:
            raise SystemExit("smaller replacement changed the archive size")
        got = read_zip(obb)
        if got["dir/beta.bin"] != small:
            raise SystemExit("smaller replacement payload mismatch")
        for name in ("alpha.bin", "gamma.bin"):
            if got[name] != original[name]:
                raise SystemExit("smaller replacement damaged %s" % name)

        # 2. Larger replacement: appended, other entries must be untouched.
        run(cli, "zip", "replace", obb, "gamma.bin", big_path)
        if os.path.getsize(obb) <= original_size:
            raise SystemExit("larger replacement did not grow the archive")
        got = read_zip(obb)
        if got["gamma.bin"] != big:
            raise SystemExit("larger replacement payload mismatch")
        if got["alpha.bin"] != original["alpha.bin"]:
            raise SystemExit("larger replacement damaged alpha.bin")
        if got["dir/beta.bin"] != small:
            raise SystemExit("larger replacement damaged dir/beta.bin")

        # 3. list reports the patched metadata.
        listing = run(cli, "zip", "list", obb).stdout
        for name in ("alpha.bin", "dir/beta.bin", "gamma.bin"):
            if name not in listing:
                raise SystemExit("listing is missing %s" % name)

        # 4. extract agrees with zipfile.
        extracted = os.path.join(tmp, "extracted.bin")
        run(cli, "zip", "extract", obb, "dir/beta.bin", extracted)
        with open(extracted, "rb") as fh:
            if fh.read() != small:
                raise SystemExit("extract produced the wrong bytes")

        # 5. compact reclaims the dead payload left behind by step 2.
        compacted = os.path.join(tmp, "compact.obb")
        run(cli, "zip", "compact", obb, compacted)
        if os.path.getsize(compacted) >= os.path.getsize(obb):
            raise SystemExit("compact did not shrink the archive")
        if read_zip(compacted) != got:
            raise SystemExit("compact changed the entry contents")

        # 6. Deflated entries are refused with a precise error code.
        deflated = os.path.join(tmp, "deflated.obb")
        with zipfile.ZipFile(deflated, "w", zipfile.ZIP_DEFLATED) as zf:
            zf.writestr("a.bin", b"x" * 4096)
        deflated_compact = os.path.join(tmp, "deflated.compact.obb")
        run(cli, "zip", "compact", deflated, deflated_compact)
        if read_zip(deflated_compact) != {"a.bin": b"x" * 4096}:
            raise SystemExit("compacting a deflated archive changed its data")
        proc = run(cli, "zip", "replace", deflated, "a.bin", small_path,
                   expect_ok=False)
        if proc.returncode == 0 or "GTT_ERR_COMPRESSED" not in proc.stderr:
            raise SystemExit(
                "deflated replacement should fail with GTT_ERR_COMPRESSED\n%s"
                % proc.stderr
            )

        # 7. Archives with a prepended stub (self-extractor style).
        with open(obb, "rb") as fh:
            raw = fh.read()
        sfx = os.path.join(tmp, "sfx.obb")
        write_file(sfx, b"MZ" + b"\x00" * 126 + raw)
        sfx_size = os.path.getsize(sfx)
        sfx_entries = read_zip(sfx)
        if sfx_entries["gamma.bin"] != big:
            raise SystemExit("prepended stub broke entry offsets")
        run(cli, "zip", "replace", sfx, "alpha.bin", small_path)
        if os.path.getsize(sfx) != sfx_size:
            raise SystemExit("smaller replacement on a stubbed archive moved it")
        if read_zip(sfx)["alpha.bin"] != small:
            raise SystemExit("stubbed archive replacement failed")

        print("verify_zip: OK")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
