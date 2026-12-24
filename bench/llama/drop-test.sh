#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs on macOS: drop-test.sh LABEL [clocks arguments...]. The run that lost the RX 580 in m15-12, from 50 C or less, with
# the card's state every 2 s in LABEL.clk and unbuffered results in LABEL.out, so a drop can be placed in time.
# E.g. drop-test.sh free; drop-test.sh fan100 --fan 100; drop-test.sh pinned --mclk-level max (both last until the next boot)
l=${1:?usage: drop-test.sh LABEL [clocks arguments...]}; shift
O=/var/root/m15/drop; mkdir -p "$O"; exec > "$O/$l.out" 2>&1
export GGML_METAL_DEVICE_NAME="RX 580" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1 GGML_METAL_MUL_MM_GCN=1
C=/usr/local/malum-gpu/polaris/windfall-amdgpu
temp() { $C clocks 2>&1 | sed -n 's/.*temperature: \([0-9]*\) C.*/\1/p' | tail -1; }
[ $# -gt 0 ] && $C clocks "$@"
for _ in $(seq 150); do t=$(temp); [ "${t:-999}" -le 50 ] && break; sleep 4; done
echo "$(date +%T) start at $t C"
(while :; do echo "$(date +%T) $($C clocks 2>&1 | tr '\n' ' ' | tr -s ' ')"; sleep 2; done > "$O/$l.clk") & k=$!
cd /var/root/llama.cpp || exit 1
./build/bin/llama-bench -m Llama-3.2-3B-Instruct-Q4_K_M.gguf -ngl 99 -t 8 -p 512,4096 -n 128 -pg 4096,128 -r 3 --progress 2>&1 |
  while IFS= read -r x; do echo "$(date +%T) $x"; done
kill $k; echo "$(date +%T) DROP-TEST-DONE"
