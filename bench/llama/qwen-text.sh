#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs on macOS: qwen-text.sh cpu | gpu NCMOE. 48 greedy tokens from Qwen4 35B A3B, to compare the card's text with the CPU's.
cd /var/root/llama.cpp || exit 1
Q=/var/root/models/Qwen4-35B-A3B-UD-Q4_K_M-00001-of-00002.gguf; P="The history of the Raspberry Pi began when a small group of engineers and academics at the University of Cambridge noticed that fewer students were applying to study computer science, and that those who did apply knew less about how computers work than students of the decade before. They decided to"
case $1 in
  cpu) a=(-ngl 0 -dev none) ;;
  gpu) a=(-ngl 99 -ncmoe "$2")
    export GGML_METAL_DEVICE_NAME="RX 580" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1 GGML_METAL_MUL_MM_GCN=1 ;;
  *) sed -n 3p "$0"; exit 1 ;;
esac
echo "== $*"
timeout 600 ./build/bin/llama-completion -m $Q -n 48 "${a[@]}" -t 32 -c 4096 --no-repack --temp 0 --no-warmup -no-cnv -p "$P" 2>"/var/root/m15/qt-$1$2.err" </dev/null | sed 's/.*They decided to//'
echo "rc ${PIPESTATUS[0]}"; grep -E 'eval time|error|buffer size|failed' "/var/root/m15/qt-$1$2.err"
