#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: bench/io/build.sh OUT_DIR
# Builds disk, mem and wake twice from the same sources with the same compiler and flags: OUT_DIR/linux/ (static, aarch64
# Linux) and OUT_DIR/macos/ (arm64 macOS, linked against libSystem.tbd, ad-hoc signed). cputicks is macOS only.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mkdir -p "${1:?usage: $0 OUT_DIR}" && cd "$1" && pwd)"
ld="$(command -v ld64.lld || compgen -c ld64.lld- | sort -V | tail -1)"
flags=(-O3 -mcpu=neoverse-n1 -Wall -Wextra)
mkdir -p "$out/linux" "$out/macos"
for p in disk mem wake cputicks; do
  [[ $p == cputicks ]] || clang "${flags[@]}" -static -pthread -o "$out/linux/$p" "$here/$p.c"
  clang "${flags[@]}" --target=arm64-apple-macos27 -nostdinc -isystem "$(clang -print-resource-dir)/include" \
    -c -o "$out/macos/$p.o" "$here/$p.c"
  "$ld" -arch arm64 -platform_version macos 27.0 27.0 -adhoc_codesign -o "$out/macos/$p" "$out/macos/$p.o" \
    "$here/libSystem.tbd"
done
echo "built $out/linux/{disk,mem,wake} and $out/macos/{disk,mem,wake,cputicks}"
