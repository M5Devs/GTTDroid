#!/bin/sh
#
# GTTDroid - gtt-radio-plugin
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Refreshes the vendored AndroidModLoader mod headers (MIT) from a pinned
# upstream commit. The repository already ships a copy; run this only when
# intentionally bumping AML.
#
#   ./scripts/fetch_aml_headers.sh [commit]
#
set -eu

COMMIT="${1:-69451dcf99c00b25a666e40cebf990551bb6d145}"
BASE="https://raw.githubusercontent.com/RusJJ/AndroidModLoader/${COMMIT}"
DEST="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)/include/mod"

for file in amlmod.h iaml.h interface.h iaudio.h logger.h logger.cpp; do
    echo "fetching mod/${file}"
    curl -fsSL "${BASE}/mod/${file}" -o "${DEST}/${file}"
done
curl -fsSL "${BASE}/LICENSE" -o "${DEST}/LICENSE.MIT"

echo "AML headers refreshed from ${COMMIT}"
