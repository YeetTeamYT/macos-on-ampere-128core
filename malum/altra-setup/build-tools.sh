#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Usage: build-tools.sh OUT_DIR
# Builds our macOS command-line tools on Linux. ld64.lld signs them ad hoc; pack_altra.py trusts their hashes.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?usage: $0 OUT_DIR}"
ld="$(command -v ld64.lld || compgen -c ld64.lld- | sort -V | tail -1)"
clang --target=arm64-apple-macos27 -ffreestanding -O2 -c "$here/../malum-xlate/apfs_grow.c" -o "$out/apfs_grow.o"
"$ld" -arch arm64 -platform_version macos 27.0 27.0 -adhoc_codesign -o "$out/apfs_grow" "$out/apfs_grow.o" "$here/libSystem.tbd"
