# Display metrics

How smooth, fast and responsive the desktop is, by rendering path: CPU (llvmpipe), GPU (radeonsi on the RX 460) with frames copied back to the CPU, and GPU straight to the screen. Numbers come from tools and logs that runs already produce; each row names its run, so its log is in `logs/`. Add a row whenever a run measures something new. Don't overwrite old rows: the table is the history.

## Paths

| Path | Draws with | Frame reaches the screen through |
|---|---|---|
| CPU | llvmpipe in `malum_gpud` (Astra's 80 cores) | shared frame file → WindowServer plug-in copy → kext's framebuffer (EFI GOP, BMC VGA) |
| GPU, copied back | radeonsi in `malum_gpud.macsi` | GPU render target → copy to the CPU → same path as CPU |
| GPU direct | radeonsi | GPU blit of each screen present into the scanout surface the RX 460's display engine shows on HDMI (`MALUM_GPU_SCANOUT`); VGA still gets the CPU path |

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

Not measured yet: GPU-on-macOS frame times and window-move fps, any end-to-end latency (input to photons), GPU direct timing.
