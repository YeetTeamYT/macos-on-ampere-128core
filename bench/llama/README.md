# llama.cpp test scripts (M15)

Run as root on the Astra's macOS, except where noted. They expect llama.cpp 3e09b63 in `/var/root/llama.cpp`, built with Windfall's `metal/llama.cpp/ggml-metal-device.patch`, and `/var/root/m15` for output.

| File | What it does |
|---|---|
| `cool-bench.sh` | 1B and 3B, both multiply kernels, each run starting from a cool card |
| `card-bench.sh "CARD NAME" LABEL STEP...` | The RX 580's published llama.cpp rows for any card, with a time limit for each run |
| `long.sh MODEL [ENV=VALUE...]` | 24 greedy tokens after a 57-token prompt, to compare text |
| `qwen-cpu.sh` | Qwen4 35B A3B on the CPU: text, then `llama-bench` |
| `qwen-gpu.sh NCMOE...` | The same model's `llama-bench` on the card, with NCMOE layers of experts in RAM |
| `qwen-text.sh cpu \| gpu NCMOE` | 48 greedy tokens from it, to compare text |
| `drop-test.sh LABEL [clocks arguments...]` | The run that lost the RX 580 without a power limit before its repaste (`m15-20` passed), with its temperature, clocks and power every 2 s |
| `sentinel-loop.sh` | "Sentinel mismatch" with the HDP fix off and on (`N=100 OP=CPY`, about 20 minutes) |
| `sentinel-diag.py` | Patches `test-backend-ops` to print the bytes that differ. Used in `m15-16` |
| `fa_probe.cpp` | One flash attention on Metal and on the CPU |
| `usb-stall-test.patch` | For `usb_ethernet.c`: drops every frame after 20,000 sent, to test the stall check (`m15-16`) |
