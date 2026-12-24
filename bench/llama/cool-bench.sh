#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs on macOS, output in /var/root/m15/t12.txt. Each run starts at 50 C or less; first with the memory clock left to DPM,
# then pinned. Before its repaste, the RX 580 fell off the PCIe bus in the last command without a 110 W power limit.
cd /var/root/m15; exec > t12.txt 2>&1
export GGML_METAL_DEVICE_NAME="RX 580" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1
C=/usr/local/malum-gpu/polaris/windfall-amdgpu
clk() { $C clocks 2>&1 | grep -E "temperature|Power management: on|package" | tr '\n' ' ' | tr -s ' '; echo; }
cool() { for i in $(seq 90); do t=$($C clocks 2>&1 | sed -n 's/.*temperature: \([0-9]*\) C.*/\1/p' | tail -1); [ "$t" -le 50 ] && break; sleep 4; done; echo "start at $t C"; }
bench() { # LABEL GCN MODEL ARGS...
  l="$1 gcn $2"; g=$2; m=$3; shift 3
  (cd ../llama.cpp; GGML_METAL_MUL_MM_GCN=$g ./build/bin/llama-bench -m $m -ngl 99 -t 8 "$@" 2>&1) | grep "| llama" | sed "s/^/$l /" | tr -s ' '; clk; }
M1=llama-3.2-1b-q8_0.gguf; M3=Llama-3.2-3B-Instruct-Q4_K_M.gguf
for s in free pinned; do [ $s = pinned ] && $C clocks --mclk-level max >/dev/null 2>&1
for g in 0 1; do for m in $M1 $M3; do for a in "-p 512 -n 0" "-p 0 -n 128"; do cool; bench "$s cool" $g $m $a -r 3; done; done; done; done
cool; bench "pinned pi" 1 $M3 -p 512,4096 -n 128 -pg 4096,128 -r 3
echo T12-DONE
