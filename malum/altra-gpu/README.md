<!-- SPDX-License-Identifier: MIT -->
# Software GPU

Runs Metal shaders on the CPU: for the desktop and apps on machines without a supported GPU, or when the card doesn't start or has no memory left. With a card, WindowServer and apps use [Windfall's renderer](../windfall/renderer/) on radeonsi instead, which `harness/astra-polaris build` makes. For apps, `local.malum-appgpud.plist` names it (`MALUM_APP_CARD`).

```text
WindowServer or app → Metal plug-in (MalumAltraMetal.m) → malum_gpud → AIR to NIR → Mesa llvmpipe → LLVM
```

The plug-in and the renderer's source are Windfall's (`malum/windfall/renderer/metal/`), shared with the Pi 5: change them there. This directory has only the llvmpipe build and the launchd jobs. How the plug-in and renderer talk, the recording, dump and trace settings (`MALUM_GPU_RECORD`, `MALUM_GPU_DUMP`, `MALUM_GPU_TRACE`), and radeonsi are in [Windfall's radeonsi README](../windfall/radeonsi/README.md).

## Build

`harness/astra-gpu` runs `build.sh` on the Astra. It needs no Apple SDK: Zig supplies the C library, and macOS's own zlib is linked by name (`libz.tbd`). The script checks out pinned sources, checks the downloads' SHA-256 and applies Windfall's patches (`malum/windfall/radeonsi/`):

| Source | License | Patch |
|---|---|---|
| [Mesa](https://gitlab.freedesktop.org/mesa/mesa) `a2ca0acb` | MIT | `mesa.patch`: builds without a GL or Vulkan driver, tunes for Neoverse N1, compiles very large shaders without optimization, converts half floats with the CPU's instructions, compiles from a copy of each shader so that the disk cache finds every variant again, and only queues, not finishes, a pass that a fragment shader reads |
| HakiOS's AIR front end, as ported in [DarwinTV](https://github.com/elkir0/darwintv) `14c2b489`, `tools/gpu/air` only | MIT | `air.patch`: llvmpipe support, constant names, views of one mip level, 16-bit images, image blocks of any size, one llvmpipe scene per pass instead of per draw, and radeonsi support; `air-textures.patch`: a pipeline's textures from its own translation |
| LLVM 21.1.8 | Apache-2.0 WITH LLVM-exception | none |
| Zig 0.17.1 (compiler only) | MIT | none |

`build.sh WORKDIR si` builds `si_probe.linux` instead, for `harness/astra-polaris record`: it tests radeonsi under Linux's amdgpu and records amdgpu's replies, which radeonsi replays on macOS. It builds [libdrm](https://gitlab.freedesktop.org/mesa/libdrm) 2.4.133 (MIT) into WORKDIR, since Mesa needs a newer one than Ubuntu's.

## Known limits

- llvmpipe compiles a shader again for each state it is drawn with, 5-6 s for the largest. `astra-desktop` compiles all those seen so far (`/usr/local/malum-gpu/draws.bin`) before it installs a new renderer, in about 20 s (`warm-shaders.sh`). A Mac that never drew a desktop has none yet: its first boot is slow, and stays black or on its last frame meanwhile. Earlier versions showed green and magenta noise there (`m14-580-9`, `m14-580-25`).
- If the renderer stops, the last frame stays on screen and only what changes is drawn again.
- `astra-polaris desktop-off` in a session that drew on the card with `MALUM_GPU_SCANOUT` leaves the last picture on screen: reboot after `boot-off` instead.
- A texture view with another pixel format keeps the original's.
- Kernels that write buffers don't return them to the CPU.
