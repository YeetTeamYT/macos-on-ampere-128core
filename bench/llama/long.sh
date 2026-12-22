#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# long.sh MODEL [ENV=VALUE...]: 24 greedy tokens after a 57-token prompt
cd /var/root/llama.cpp; m=$1; shift
export GGML_METAL_DEVICE_NAME="RX 580" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1
L="The history of the Raspberry Pi began when a small group of engineers and academics at the University of Cambridge noticed that fewer students were applying to study computer science, and that those who did apply knew less about how computers work than students of the decade before. They decided to"
echo "$* : $(env "$@" timeout 90 ./build/bin/llama-completion -m $m -n 24 -ngl ${NGL:-99} --temp 0 --no-warmup -no-cnv -p "$L" 2>/var/tmp/long.err < /dev/null | tr '\n' ' ' | sed 's/.*They decided to//')"
