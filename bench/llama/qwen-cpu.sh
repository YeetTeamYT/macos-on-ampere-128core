#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs on macOS, output in /var/root/m15/q0.txt. UNFINISHED: in m15-12 it was still repacking weights, on one thread, after
# 6 minutes; --no-repack should skip that (not tried).
cd /var/root/llama.cpp; exec > /var/root/m15/q0.txt 2>&1
Q=/var/root/models/Qwen4-35B-A3B-UD-Q4_K_M-00001-of-00002.gguf; P="The history of the Raspberry Pi began when a small group of engineers and academics at the University of Cambridge noticed that fewer students were applying to study computer science, and that those who did apply knew less about how computers work than students of the decade before. They decided to"
timeout 400 ./build/bin/llama-completion -m $Q -n 48 -ngl 0 -dev none -t 32 -c 4096 --temp 0 --no-warmup -no-cnv -p "$P" 2>/var/root/m15/q0.err </dev/null; echo; echo TEXT-DONE
timeout 900 ./build/bin/llama-bench -m $Q -ngl 0 -dev none -t 32 -p 512 -n 128 -r 3 2>&1 | grep -E "^\||error"; echo Q0-DONE
