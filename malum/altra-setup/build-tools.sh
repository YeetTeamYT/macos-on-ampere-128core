#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Usage: build-tools.sh OUT_DIR
# Builds our macOS command-line tools and Malum's Metal plug-in on Linux. ld64.lld signs them ad hoc; pack_altra.py trusts their hashes.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?usage: $0 OUT_DIR}"
ld="$(command -v ld64.lld || compgen -c ld64.lld- | sort -V | tail -1)"
for src in "$here/../malum-xlate/apfs_grow.c" "$here/usb_ethernet.c"; do
  tool="$(basename "$src" .c)"
  clang --target=arm64-apple-macos27 -ffreestanding -fblocks -O2 -Wall -Wextra -c "$src" -o "$out/$tool.o"
  "$ld" -arch arm64 -platform_version macos 27.0 27.0 -adhoc_codesign -o "$out/$tool" "$out/$tool.o" "$here/libSystem.tbd"
done
MALUM_OUT_DIR="$out" MALUM_CFLAGS=-DTARGET_ALTRA=1 python3 "$here/../windfall/renderer/metal/build_altra_metal.py"
