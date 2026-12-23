#!/bin/bash
# SPDX-License-Identifier: MIT
# Usage: warm-shaders.sh RENDERER
# Runs in macOS as root, from harness/astra-desktop: compiles the shader of every draw state seen so far (draws.bin) into
# llvmpipe's cache, so that RENDERER's first boot doesn't. Finds them there already if the last build had the same shaders.
set -u
dir=/usr/local/malum-gpu job=/Library/LaunchDaemons/local.malum-gpud.plist
[ -s $dir/draws.bin ] || { echo "no draw states seen yet: the next boot compiles its shaders itself"; exit 0; }
args=() i=1
while a="$(plutil -extract "ProgramArguments.$i" raw -o - $job 2>/dev/null)"; do args+=("$a"); i=$((i + 1)); done
[ ${#args[@]} -ge 2 ] || { echo "no arguments in $job" >&2; exit 1; }
parts=24 log="$(mktemp -d /private/tmp/warm.XXXXXX)" # each a process with one thread
for ((p = 0; p < parts; p++)); do
  RWA_SOFTWARE=1 LP_NUM_THREADS=0 MESA_SHADER_CACHE_DIR=$dir/cache MESA_SHADER_CACHE_MAX_SIZE=4G \
    "$1" --warm "$p" "$parts" "${args[@]}" > "$log/$p" 2>&1 &
done
wait
grep -h '^refusal' "$log"/* | sort | uniq -c | head -5
awk '/^warmed .* draw states/ { n += $2; r += substr($5, 2); if ($8 > t) t = $8; k++ }
  END { printf "compiled ahead: %d draw states, %d refused, %.0f s, %d of '$parts' processes\n", n, r, t, k; exit k != '$parts' }' "$log"/*
rc=$?
rm -rf "$log"
exit $rc
