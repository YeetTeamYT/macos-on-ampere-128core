<!-- SPDX-License-Identifier: MIT -->
# Software GPU

Runs the Metal shaders of macOS's WindowServer on the CPU, for machines without a supported GPU.

```text
WindowServer → Metal plug-in (malum-metal/MalumV3DMetal.m) → FIFO → malum_gpud → AIR to NIR → Mesa llvmpipe → LLVM
```

Malum's daemon does the same on the Pi 5's GPU. With `TARGET_ALTRA=1` it uses llvmpipe instead, and three things are new: it learns pipelines from the plug-in while running, runs compute kernels, and has mip levels.

## Build

`harness/astra-gpu` runs `build.sh` on the Astra. It needs no Apple SDK: Zig supplies the C library, and macOS's own zlib is linked by name (`libz.tbd`). The script checks out pinned sources, checks the downloads' SHA-256 and applies two patches:

| Source | License | Patch |
|---|---|---|
| [Mesa](https://gitlab.freedesktop.org/mesa/mesa) `a2ca0acb` | MIT | `mesa.patch`: builds without a GL or Vulkan driver, tunes for Neoverse N1, compiles very large shaders without optimization, converts half floats with the CPU's instructions, compiles from a copy of each shader so that the disk cache finds every variant again, and only queues, not finishes, a pass that a fragment shader reads |
| HakiOS's AIR front end, as ported in [DarwinTV](https://github.com/elkir0/darwintv) `14c2b489`, `tools/gpu/air` only | MIT | `air.patch`: llvmpipe support, constant names, views of one mip level, 16-bit images, image blocks of any size, one llvmpipe scene per pass instead of per draw, and radeonsi support (below) |
| LLVM 21.1.8 | Apache-2.0 WITH LLVM-exception | none |
| Zig 0.17.1 (compiler only) | MIT | none |

## Test on Linux

`MALUM_GPU_RECORD=FILE` in the daemon's environment makes it record everything the plug-in sends (up to 8 GB). Replay that on Linux, with the shader libraries copied from your macOS:

```bash
malum/altra-gpu/build.sh WORKDIR host
mkdir -p /tmp/gpu
RWA_SOFTWARE=1 WORKDIR/malum_gpud.linux quartzcore.metallib pipelines.bin SkyLightShaders.air64.metallib mpsimage.metallib &
INJECT=0 WARM=45 python3 malum/altra-gpu/test/replay_rec.py FILE out 100
```

With `0` in place of `100` it keeps no frames and prints how long the daemon took, to time a change to it.

Recordings show the screen's contents, and the libraries are Apple's: never commit either.

`MALUM_GPU_DUMP=N:DIR` writes every texture to DIR at the Nth present. `test/cmptex.py DIR_A DIR_B` lists the textures where two renderers differ, to find the pass that goes wrong.

## AMD GPUs on Linux (experiment)

`build.sh WORKDIR si` builds `malum_gpud.si`, which can also run on Mesa's radeonsi. It builds [libdrm](https://gitlab.freedesktop.org/mesa/libdrm) 2.4.133 (MIT) into WORKDIR, since Mesa needs a newer one than Ubuntu's. It runs under Linux's amdgpu driver, to test the shaders on real hardware before there is a macOS driver:

```bash
RWA_RADEONSI=/dev/dri/renderD128 WORKDIR/malum_gpud.si quartzcore.metallib pipelines.bin SkyLightShaders.air64.metallib mpsimage.metallib &
```

The render node needs the `render` group or root. Metal names textures, samplers and images by index and radeonsi by variable, as GL does, so `air.patch` adds one variable per index. Metal's buffer n goes to constant slot n + 1, because radeonsi keeps slot 0 for GL's uniforms. Empty image slots get placeholder variables, and each sampler's index counts as a used texture, so that radeonsi uploads their descriptors.

## Known limits

- Apps get no Metal device. macOS 27's CoreImage has no other way to draw, so Finder's folder and document icons are blank.
- A texture view with another pixel format keeps the original's.
- Kernels that write buffers don't return them to the CPU.
