#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: bench/hpl/build.sh OUT_DIR
# Builds HPL 2.3 for macOS on Linux: one MPI rank, Apple's Accelerate for BLAS. Writes OUT_DIR/xhpl and OUT_DIR/HPL.dat.
# HPL is downloaded, not kept in this repo; see docs/HPL.md.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mkdir -p "${1:?usage: $0 OUT_DIR}" && cd "$1" && pwd)"
url=https://www.netlib.org/benchmark/hpl/hpl-2.3.tar.gz
sum=32c5c17d22330e6f2337b681aded51637fb6008d3f0eb7c277b163fadd612830
ld="$(command -v ld64.lld || compgen -c ld64.lld- | sort -V | tail -1)"
[[ -s "$out/hpl-2.3.tar.gz" ]] || curl -fsSL -o "$out/hpl-2.3.tar.gz" "$url"
echo "$sum  $out/hpl-2.3.tar.gz" | sha256sum -c --quiet
rm -rf "$out/hpl-2.3" "$out/obj" && mkdir -p "$out/obj"
tar -xzf "$out/hpl-2.3.tar.gz" -C "$out"
src="$out/hpl-2.3"
# Our headers stand in for the macOS SDK's; clang's own give stdarg.h and stddef.h.
flags=(--target=arm64-apple-macos27 -nostdinc -isystem "$(clang -print-resource-dir)/include" -I "$here/include"
       -I "$src/include" -DHPL_CALL_CBLAS -DHPL_USE_CLOCK -DSTDC_HEADERS -O3 -mcpu=neoverse-n1 -w)
for f in "$src"/src/*/*.c "$src"/testing/{ptest,matgen,timer,pmatgen,ptimer}/*.c "$here/mpi1.c"; do
  clang "${flags[@]}" -c "$f" -o "$out/obj/$(basename "$f" .c).o"
done
"$ld" -arch arm64 -platform_version macos 27.0 27.0 -adhoc_codesign -o "$out/xhpl" "$out"/obj/*.o \
  "$here/libSystem.tbd" "$here/Accelerate.tbd"
cp "$here/HPL.dat" "$out/HPL.dat"
echo "built $out/xhpl"
