#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs on macOS, output in /var/root/m15/q1.txt: qwen-gpu.sh NCMOE... benchmarks Qwen4 35B A3B on the card with the experts
# of the first NCMOE layers in RAM (99: all of them), and logs the card's state every 5 s in q1.clk.
# NOPO=0 copies the experts to the card for prompts, which is slower. T: CPU threads, R: repetitions.
cd /var/root/llama.cpp || exit 1; exec > /var/root/m15/q1.txt 2>&1
export GGML_METAL_DEVICE_NAME="RX 580" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1 GGML_METAL_MUL_MM_GCN=1
C=/usr/local/malum-gpu/polaris/windfall-amdgpu
(while :; do echo "$(date +%T) $($C clocks 2>&1 | tr '\n' ' ' | tr -s ' ')"; sleep 5; done > /var/root/m15/q1.clk) & k=$!
for n in "$@"; do
  echo "== ncmoe $n $(date +%T)"
  ./build/bin/llama-bench -m /var/root/models/Qwen4-35B-A3B-UD-Q4_K_M-00001-of-00002.gguf -ngl 99 -ncmoe "$n" -t "${T:-24}" --repack 0 -lm none -nopo "${NOPO:-1}" -p 512 -n 128 -r "${R:-2}" --progress
done
kill $k; echo "$(date +%T) Q1-DONE"
