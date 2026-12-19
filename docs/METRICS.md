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

Every path sits at 30 fps, even GPU direct with no copy back, whose renderer is done 3.3 ms into each 33.6 ms: the pace comes from WindowServer or the kext's swap, not from drawing. The copy back to the CPU costs 14 ms a frame.

Not measured yet: any end-to-end latency (input to photons); per-stage times for llvmpipe.
