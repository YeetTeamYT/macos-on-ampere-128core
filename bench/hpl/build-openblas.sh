#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: [ZIG=/path/to/zig] bench/hpl/build-openblas.sh OUT_DIR
# Links the HPL that build.sh built in OUT_DIR to OpenBLAS instead of Accelerate. Writes OUT_DIR/xhpl-openblas.
# Needs zig (made with 0.17.1), whose bundled macOS headers OpenBLAS needs, make, gcc and about 500 MB. See docs/HPL.md.
set -euo pipefail
out="$(cd "${1:?usage: $0 OUT_DIR}" && pwd)"
zig="$(command -v "${ZIG:-zig}")" || { echo "zig not found; set ZIG" >&2; exit 1; }
[[ -s "$out/obj/mpi1.o" ]] || { echo "run build.sh $out first" >&2; exit 1; }
version=0.3.34
url="https://github.com/OpenMathLib/OpenBLAS/releases/download/v$version/OpenBLAS-$version.tar.gz"
sum=cd7e129868320cc2d033afa920e31202dfe0b8066a5b66661900ccc0f197dfed
tar="$out/OpenBLAS-$version.tar.gz"
[[ -s "$tar" ]] || curl -fsSL -o "$tar" "$url"
echo "$sum  $tar" | sha256sum -c --quiet
src="$out/openblas"
rm -rf "$src" && mkdir -p "$src"
tar -xzf "$tar" -C "$src" --strip-components=1
export ZIG_GLOBAL_CACHE_DIR="$out/zig-cache" ZIG_LOCAL_CACHE_DIR="$out/zig-cache"
# OpenBLAS adds -march and -mtune flags in gcc's spelling, which zig rejects.
cat > "$out/zig-cc" <<EOF
#!/usr/bin/env bash
args=()
for a in "\$@"; do case "\$a" in -mcpu=*|-mtune=*|-march=*) ;; *) args+=("\$a") ;; esac; done
exec "$zig" cc -target aarch64-macos -mcpu=neoverse_n1 -fno-sanitize=undefined -w "\${args[@]}"
EOF
printf '#!/bin/sh\nexec "%s" ar "$@"\n' "$zig" > "$out/zig-ar"
printf '#!/bin/sh\nexec "%s" ranlib "$@"\n' "$zig" > "$out/zig-ranlib"
chmod +x "$out"/zig-{cc,ar,ranlib}
make -C "$src" -j"$(nproc)" libs CC="$out/zig-cc" HOSTCC=gcc AR="$out/zig-ar" RANLIB="$out/zig-ranlib" \
  TARGET=NEOVERSEN1 OSNAME=Darwin CROSS=1 NOFORTRAN=1 NO_SHARED=1 NO_LAPACK=1 NO_AFFINITY=1 USE_THREAD=1 USE_OPENMP=0 \
  NUM_THREADS=128 BUILD_DOUBLE=1 BUILD_SINGLE=0 BUILD_COMPLEX=0 BUILD_COMPLEX16=0 > "$out/openblas.log" 2>&1 ||
  { tail -20 "$out/openblas.log" >&2; exit 1; }
"$out/zig-cc" -O2 -o "$out/xhpl-openblas" "$out"/obj/*.o "$src/libopenblas.a"
echo "built $out/xhpl-openblas"
