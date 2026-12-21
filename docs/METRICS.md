# Display metrics

How smooth, fast and responsive the desktop is, by rendering path: CPU (llvmpipe), GPU (radeonsi on the RX 460) with frames copied back to the CPU, and GPU straight to the screen. Numbers come from tools and logs that runs already produce; each row names its run, so its log is in `logs/`. Add a row whenever a run measures something new. Don't overwrite old rows: the table is the history.

## Paths

| Path | Draws with | Frame reaches the screen through |
|---|---|---|
| CPU | llvmpipe in `malum_gpud` (Astra's 80 cores) | shared frame file → WindowServer plug-in copy → kext's framebuffer (EFI GOP, BMC VGA) |
| GPU, copied back | radeonsi in `malum_gpud.macsi` | GPU render target → copy to the CPU → same path as CPU |
| GPU direct | radeonsi | GPU blit of each screen present into the scanout surface the RX 460's display engine shows on HDMI (`MALUM_GPU_SCANOUT`); VGA still gets the CPU path, except in scanout-only mode, where VGA stops changing |

## Measurements

| Date | Run | Path | Where | Metric | Value | Notes |
|---|---|---|---|---|---|---|
| 2026-12-18 | `m12-speed1-20261218-131545` | CPU | macOS | scripted window move | 24–27 fps | was 18–19 before M12 |
| 2026-12-18 | `m12-speed1-20261218-131545` | CPU | macOS | renderer wait per frame | 2.7–4.4 ms | plug-in timing |
| 2026-12-18 | `m12-speed1-20261218-131545` | CPU | macOS | frame copy into the drawable | 0.43 ms | all cores |
| 2026-12-18 | `m12-speed1-20261218-131545` | CPU | macOS | WindowServer between presents | 33–44 ms | |
| 2026-12-18 | `m12-speed1-20261218-131545` | CPU | macOS | kext full-frame compose | 3.5 ms, 60 per s | even when nothing changed (fixed in speed2) |
| 2026-12-18 | `m12-speed2-20261218-135057` | CPU | macOS | scripted window move | 30 fps | |
| 2026-12-18 | `m12-speed2-20261218-135057` | CPU | macOS | mouse drag | ~8 cursor updates/s | `Xghfc` shader recompiles stall WindowServer 6–7 s at a time |
| 2026-12-18 | `m12-speed3-20261218-142438` | CPU | macOS | scripted window move | 30 fps (302 moves in 10 s) | |
| 2026-12-19 | `m13-replay1-20261219-101409` (Linux replay) | GPU, copied back | Linux, amdgpu | recording replay (151 presents, 10523 draws) | 3.30 s; present median 7.3 ms, p95 10.0 ms, max 190 ms | `replay_rec.py`, `AMD_DEBUG=nodcc,no2d` |
| 2026-12-19 | `m13-default1-20261219-113247` | GPU, copied back | macOS | desktop renders correctly | yes, no hang | first correct radeonsi desktop on macOS; not timed yet |
| 2026-12-19 | `m13-scanout1-20261219-123500` | GPU direct | macOS | HDMI scanned out from the GPU's own blit | yes, matches VGA | no cursor on HDMI yet; not timed yet |
| 2026-12-19 | `m13-cursor2-20261219-125814` | GPU direct | macOS | cursor on HDMI | RX 460 hardware cursor | the kext rewrites the glyph only when it changes; a move is register writes only |
| 2026-12-19 | `m13-cursor2-20261219-125814` | CPU | macOS | scripted window move, 70 s (`test/move.js`) | 29.7 fps (2080 moves) | kext 294–297 frames per 10 s; same boot as the next two rows |
| 2026-12-19 | `m13-cursor2-20261219-125814` | GPU, copied back | macOS | scripted window move, 70 s | 28.4 fps (1991 moves) | kext 274–282 frames per 10 s |
| 2026-12-19 | `m13-cursor2-20261219-125814` | GPU direct | macOS | scripted window move, 70 s | 21.2 fps (1481 moves) | HDMI shows each present (~1470); the copy back for VGA still runs, after the blit |
| 2026-12-19 | `m13-cursor2-20261219-125814` | GPU direct | macOS | cursor follows the mouse on HDMI | yes | JetKVM `move_mouse` to 640,360: CUR_POSITION 0x03bb0217 (955,535 = 1920x1080 scale, hotspot) |
| 2026-12-19 | `m13-timing1-20261219-141031` | CPU | macOS | scripted window move, 70 s | 30.2 fps (2117 moves) | the boot's llvmpipe renderer (older build: no stage times) |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU, copied back | macOS | scripted window move, 70 s | 30.0 fps (2102 moves) | |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU, copied back | macOS | present: every / draws' wait / copy to CPU | 34.0 / 1.40 / 13.9 ms | renderer's `present times`, means of 300 |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU direct | macOS | scripted window move, 70 s | 29.3 fps (2056 moves) | boot 42's 21 fps did not come back |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU direct | macOS | present: every / draws' wait / blit + copy to CPU | 34.8 / 1.39 / 16.2 ms | the copy waits for the blit too |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU direct, scanout only | macOS | scripted window move, 70 s | 30.4 fps (2125 moves) | `MALUM_GPU_SCANOUT_ONLY=1`: VGA stops changing |
| 2026-12-19 | `m13-timing1-20261219-141031` | GPU direct, scanout only | macOS | present: every / draws' wait / blit done | 33.6 / 1.39 / 1.93 ms | frame on HDMI 3.3 ms after the present arrives; renderer idle ~90% |
| 2026-12-19 | `m13-pace1-20261219-143458` | all four | macOS | scripted window move, 70 s, kext `malum_iomfb_pace=1` | 30.2 / 30.0 / 29.2 / 30.3 fps | CPU / GPU copied back / GPU direct / scanout only: completing swaps on the tick changes nothing |
| 2026-12-19 | `m13-pace1-20261219-143458` | all | macOS | kext frame wait per changed swap | 0–5 µs | swaps arrive after the tick already; WindowServer swaps 60/s, half with no new frame |
| 2026-12-19 | `m13-pace1-20261219-143458` | GPU direct, scanout only | macOS | plug-in: present wait / WindowServer gap between presents | 3.4 / 30 ms | the plug-in's own `gpu present` log; the renderer handles other requests in 0.6 ms a frame |
| 2026-12-19 | `m13-pace3-20261219-145627` | CPU | macOS | window move at `HZ` 1000, 70 s: frames on screen | 29.6/s (kext 295–297 per 10 s) | 12838 moves; kext `malum_iomfb_pace=3` (vblanks from a thread) |
| 2026-12-19 | `m13-pace3-20261219-145627` | GPU, copied back | macOS | same: frames / present every / copy to CPU | 29.4/s / 34.0 ms / 14.0 ms | kext 291–296 per 10 s |
| 2026-12-19 | `m13-pace3-20261219-145627` | GPU direct | macOS | same: frames / present every / blit + copy to CPU | 29.4/s / 34.0 ms / 16.3 ms | |
| 2026-12-19 | `m13-pace3-20261219-145627` | GPU direct, scanout only | macOS | same: frames / present every / draws' wait + blit | **57.6/s** / 17.3 ms / 1.1 + 1.06 ms | first path past 30: the copy back to the CPU was what held frames at 30. HDMI flashed half-drawn frames while moving (white, brown, black below a line) |
| 2026-12-19 | `m13-flip1-20261219-152851` | GPU direct, scanout only | macOS | window move at `HZ` 1000: frames / present every | 54–58/s / 17.8–19.8 ms | default pacing (`malum_iomfb_pace=0`): the vblank thread is not what gets past 30 |
| 2026-12-19 | `m13-flip2-20261219-154454` | GPU direct | macOS | present every, swap waiting for the flip to latch | 47 ms (copy back on) / 33.4 ms (scanout only) | waiting at each swap costs a third to a half of the frames; reverted |
| 2026-12-19 | `m13-flip4-20261219-161106` | GPU direct, scanout only, three buffers | macOS | window move at `HZ` 1000: present every | 18.7 ms (54/s) | page flipping costs nothing measurable over boot 46 |
| 2026-12-19 | `m13-trace1-20261219-170843` | GPU direct, three buffers | macOS | flips / time from a frame's copy to its flip on screen | 60/s / 16.0–20.2 ms, median 17.1 | the frame shows one refresh after it is copied; copy back on |
| 2026-12-19 | `m13-mclk1-20261219-181615` | GPU direct, memory at 1750 MHz | macOS | window move at `HZ` 1000: present every / draws' wait + blit + copy to CPU | 34.5 ms (29/s) / 0.88 + 0.07 + 14.2 ms | clean on HDMI in 8 of 8 captures (at 300 MHz: 2–5 of 8 broken); draws' wait 1.39 → 0.88 ms, copy to CPU 16.1 → 14.2 ms |
| 2026-12-19 | `m13-mclk1-20261219-181615` | GPU direct, scanout only, memory at 1750 MHz | macOS | same: present every / draws' wait + blit | **17.6 ms (57/s)** / 0.88 + 0.40 ms | **clean on HDMI in 8 of 8**: the first fast and clean GPU-to-screen path; VGA stops changing in this mode |
| 2026-12-19 | `m13-accept1-20261219-183050` | GPU direct, scanout only, memory at 1750 MHz | macOS | same: present every | 17.2–17.5 ms (57–58/s) | the PR's build; clean in 8 of 8 |
| 2026-12-19 | `m13-polany1-20261219-193330` | GPU direct, scanout only, memory at 1750 MHz | macOS | window move at `HZ` 1000: present every / draws' wait + blit | 17.3–17.6 ms (57/s) / 0.87 + 0.35 ms | per-card recording (`gpu.rec`); clean in 6 of 6; same as boot 57 |
| 2026-12-19 | `m13-polany1-20261219-193330` | llama.cpp, Metal on the RX 460 | macOS | Llama 3.2 1B Q8_0, `llama-bench` pp128 / tg64 | 23.1 / 7.9 t/s | PectinPolaris through `GGML_METAL_DEVICE_NAME="RX 460"`; first llama.cpp run on the Astra; output equals the CPU's |
| 2026-12-19 | `m13-polany1-20261219-193330` | llama.cpp, Metal on the RX 460, `GGML_METAL_SIMDGROUP_MM=1` | macOS | same, pp128 | 125.7 t/s | matrix-matrix kernels: 5.4× the prompt speed; same text as the CPU |
| 2026-12-19 | `m13-polany1-20261219-193330` | llama.cpp, CPU | macOS | same, pp128 / tg64, 32 threads | 1279.7 / 37.5 t/s | `-dev none`; the target the card has to beat |
| 2026-12-20 | `m13-points-20261220-010822` | GPU direct, scanout only | macOS | Safari, `test/scroll.html` (self-scrolling, 200 cards) | page: 59.9 fps, worst frame 20 ms | the page's own `requestAnimationFrame` count; the renderer recorded every request this boot, so its present times (21–42 ms) are not comparable |
| 2026-12-20 | `m13-pointfix-20261220-014713` | GPU direct, scanout only | macOS | window move at `HZ` 1000, 40 s: present every / hitches per 300 presents | 17.3–18.0 ms (56–58/s) / 10–18 over 25 ms, 1–3 over 50 ms, longest 67–101 ms | first hitch counts; the renderer's draws' wait stays 0.9 ms, so the gaps are WindowServer's |
| 2026-12-20 | `m13-pointfix-20261220-014713` | GPU direct, scanout only | macOS | Safari, `test/scroll.html`: page / screen | page 58.2 fps (worst 21 ms) / present every 50.4 ms (**20/s**), every gap over 25 ms | ~228 draws a frame of ~40 KB each through the FIFO; `sample WindowServer`: the render thread waits in `malum_gpu_wr` (poll/write) — the renderer spends 15 ms a frame reading them |
| 2026-12-20 | `m13-sizes2-20261220-024054` | GPU direct, scanout only | macOS | window move / Safari `test/scroll.html` (screen) | 17.1–17.4 ms, 7–8 gaps over 25 ms per 300, longest 84–100 ms / page 60.0 fps, present every 34.1–34.4 ms (29/s), 11–13 gaps over 50 ms | MG_SIZES + MG_SAME: Safari's draw data 9 MB → 1.25 MB a frame; the FIFO still limits |
| 2026-12-20 | `m13-ring2-20261220-031040` | GPU direct, scanout only | macOS | window move / Safari screen | 17.0–17.3 ms, 5–6 gaps over 25 ms, longest 100 ms / present every 33.3–33.4 ms (30/s), 0–1 gaps over 50 ms, longest 38–90 ms | requests through the shared ring; renderer's other requests 10.6 ms a frame |
| 2026-12-20 | `m13-dispatch2-20261220-035444` | GPU direct, scanout only | macOS | window move / Safari screen | 16.9–17.5 ms, 5–8 gaps over 25 ms, longest 100 ms / present every 31.1–31.9 ms (31–32/s), 0–2 gaps over 50 ms, longest 34 ms (one window 77 ms) | dispatches unwaited: other requests 1.7 ms, draws' wait 7.7 ms a frame |
| 2026-12-20 | `m13-flush2-20261220-044419` | GPU direct, scanout only | macOS | window move / Safari screen | 16.9–17.3 ms, 5–7 gaps over 25 ms, longest 100 ms / present every 17.9–19.2 ms (**52–56/s**), 22–42 gaps over 25 ms, 0–2 over 50 ms, longest 33–34 ms (one window 79 ms) | each pass flushed to the GPU when the next starts: draws' wait 5.6 ms, other requests 2.6 ms |
| 2026-12-20 | `m13-direct-20261220-081754` | GPU direct, scanout only | macOS | window move / Safari screen | 17.2–17.3 ms, 5–10 gaps over 25 ms, longest 83–100 ms; move.js 5716 moves in 20 s (was 4262), its longest step 48 ms / present every 16.7–16.9 ms (**59–60/s**), 1–3 gaps over 25 ms per 300 (was 58–74 on boot 77), longest 33–67 ms | the kext no longer composes VGA (3.5 ms a swap) when the frame was page-flipped; kext swaps 594–599 per 10 s. Safari's restored window right after boot still had 40–55 gaps |
| 2026-12-21 | `windfall2-20261221-014130` | GPU direct, scanout only, Windfall | macOS | window move, `move.js 20 1000` / renderer presents | 5715 moves in 20 s, longest step 33.7 ms / every 16.9–17.6 ms, 5–13 gaps over 25 ms per 300, longest 83–100 ms | first boot on Windfall's driver and user space; M13: 5716 moves, longest 48 ms |
| 2026-12-21 | `windfall2-20261221-014130` | radeonsi on Windfall (`si_probe.mac`) | macOS | VRAM copy / CPU readback | 84.2 GB/s / 14.5 GB/s | all checks pass; M13: 80–90 / 10–14 |
| 2026-12-21 | `windfall2-20261221-014130` | llama.cpp, Metal on the RX 460 through Windfall's PectinPolaris, `GGML_METAL_SIMDGROUP_MM=1` | macOS | Llama 3.2 1B Q8_0, `llama-bench` pp128 / tg64 | 170.5 / **43.8** t/s | M13: 125.7 / 7.9; generation now beats the 32-core CPU (37.5). Same 48 tokens as the CPU (`bench-llama-windfall2-text-20261221`). llama-bench's 64 CPU threads starve Malum's CPU-drawn app Metal: NotificationCenter dropped its widgets until restarted |
| 2026-12-21 | `m14-580-13-20261221-143739` | GPU direct, scanout only, RX 580 | macOS | window move, `move.js 20 1000` (twice) / renderer presents | 4841 and 5208 moves in 20 s, longest step 43.5 / 42.5 ms / every 16.9–17.4 ms, 4–9 gaps over 25 ms per 300, longest 83–100 ms | first RX 580 numbers. Per present: draws' wait 0.92 ms, scanout 0.27 ms (RX 460 at M13: 1.39 and 1.93 ms). Fewer moves than the 460's 5715 on Windfall's stack, with this repo's older renderer; WindowServer's 100 ms gaps are the same |
| 2026-12-21 | `m14-580-8-20261221-124714` | Metal compute, RX 580 | macOS | `polaris-metal-test --system`: 64 MiB fill / VRAM copy | 1.36 ms (49.3 GB/s) / 1.02 ms (65.5 GB/s) | memory at 2100 MHz |
| 2026-12-21 | `m14-580-13-20261221-143739` | RX 580 power | macOS | GPU package power and temperature: desktop idle / `polaris-metal-test` in a loop for 5 min | 42.5 W, 49 °C / 49–87 W, peak 53 °C | the SMC drives the fan (17%, ~880 RPM); engine 300 MHz idle, up to 1185 MHz under load; memory held at 2100 MHz for HDMI |
| 2026-12-21 | `m14-580-12-20261221-142018`, `m14-580-13-20261221-143739` | RX 580, whole machine | wall (Home Assistant outlet, owner's screenshot) | Linux idle / macOS radeonsi desktop idle / `polaris-metal-test` loop | ~120 W / ~176–180 W / 185–227 W | the card reports ~42 W at idle, so the ~55–60 W over Linux is the rest of the machine under macOS (CPU spinning, e.g. NVMe pollers; not measured). Earlier: ~10 W off, 150–160 W macOS `--no-pm` without the GPU desktop |

Every path sat at 30 fps in the 60 Hz move test because the test caps itself: `setFrameOrigin` waits about a frame for WindowServer, then the script pauses another 1/60 s, so each move takes two frames. The scripted window-move rows before boot 45 measure that cap, not the paths. From boot 45 the test runs at `HZ` 1000 and the metric is frames delivered: the renderer's present interval and the kext's changed swaps. The copy back to the CPU costs 14 ms a frame.

Not measured yet: any end-to-end latency (input to photons); per-stage times for llvmpipe.
