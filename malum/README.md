# Malum files for the Altra

The parts of [Project Malum](https://github.com/Cam396/ProjectMalum) this repo builds, plus the Altra target. Nothing here is sent to Malum.

- **Source:** `e7290cadae` on Malum's `main` (2026-12-15), imported byte for byte in its own commit, at the same relative paths.
- **License:** MIT, © 2026 cam396 ([LICENSE](LICENSE)). Our additions here are MIT too.

| File | Status |
|---|---|
| `malum-xlate/malum_el2.c`, `malum-xlate/malum_el2.S` | Modified: `TARGET_ALTRA` added; Pi 5 and QEMU builds stay byte-identical |
| `malum-xlate/malum_el1_shim.c`, `malum-xlate/inject_el1_shim.py` | Modified: `--altra` builds it with `TARGET_ALTRA`, which emulates FJCVTZS, SHA-3 and FRINT32/64 on the thread's saved registers, so results survive the return to EL0, and sets FPSR's flags. The live-register versions lost every SIMD result. Pi 5 shim stays byte-identical |
| `tests/test_el1_simd.py`, `tests/el0_simd_probe.c` | New: that emulation against exact models of the Arm pseudocode, on the host and on macOS |
| `malum-xlate/malum_handoff.h`, `malum-xlate/pack_altra.py`, `malum-xlate/xnu_cpus.py`, `tests/test_pack_altra.py` | New |
| `malum-kext/nvme_bcm2712.cpp`, `malum-kext/malum_pi5_entry.cpp`, `malum-kext/malum_platform.hpp` | Modified: `TARGET_ALTRA` added. It builds only the NVMe driver, for one drive serial, and takes OSKext's lock before registering classes; on Altra the I/O path keeps up to 63 commands in flight, polled by the waiting threads, and skips cache maintenance once the drive's No Snoop is off; Pi 5 objects stay byte-identical |
| `malum-kext/build_malum_kext.py` | Modified: `--altra` added, which also reserves x18 |
| `malum-kext/apple_usb_patches.py` | Modified: `altra` option, which skips the Pi 5's DMA and cache hooks |
| `malum-kext/iomfb_pi5.cpp` | Modified: no Pi firmware calls with `TARGET_ALTRA`, and a swap of the same surface with the same unlock seed and cursor is skipped, and a frame the RX 460 page-flips is not composed for VGA; Pi 5 object stays byte-identical |
| `malum-kext/graphics_altra.cpp` | New: RAM screen copied to the VGA, and the accelerator for the Metal plug-in. Follows Malum's `display_bcm2712.cpp` and `malum_v3d_service.cpp` |
| `malum-kext/kext_lock_altra.hpp` | New: the OSKext lock guard `graphics_altra.cpp` had, shared with `polaris_accel.cpp` |
| `malum-kext/sysinfo_altra.cpp` | New: sets `effective-production-status-ap` to 1 in `/chosen` (boot-arg `malum_devfused=1` keeps the booted 0) and `IOPrimaryInterface` on en0, so Geekbench Browser keeps the Astra's results; `pack_altra.py` also always boots with `-engineering_sample_hide_status`. Same idea as Project Malum `b576465` for the Pi 5, written for the Astra |
| `malum-kext/usb_altra.cpp` | New: the Astra's USB controller for Apple's driver. The method is Malum's `docs/APPLE-USB-STACK.md` |
| `malum-kext/gpu_pci_altra.cpp`, `gpu_pci_altra.hpp` | New: lists the PCIe GPU as 00:01.0 on that bridge, from a read-only copy of its config space, and names its slot for System Information. Then it checks the GPU's BARs against the machine config, turns on memory decode, copies the option ROM and publishes the accelerator |
| `malum-kext/polaris_accel.cpp`, `polaris_accel.hpp` | From [pectin](https://github.com/Cosmo/pectin)'s fork, branch `claude/project-thread-463tfg` `58abd00` (MIT), `drivers/pci/polaris_accel.*`: the kernel side of Metal compute on a Polaris GPU, which owns the GFX ring. Changed: always an IOAccelerator, never an IOGPU, so WindowServer keeps Malum's device (its Metal plug-in, PectinPolaris, is headless). Its user client adds the register BAR (root only), the ROM copy, an IDS selector and MIRROR (root only: the Astra's display copies its frames to the card's scanout surface too, in `graphics_altra.cpp`), and the handoff reads the VRAM size. Loads IOGraphicsFamily, then registers its classes under the OSKext lock, so IOAccelerator's metaclass exists first |
| `malum-kext/gen_vma2_kpi.py`, `malum-kext/vma2_kpi.hpp` | Modified: recursive lock functions, DeviceTree and IORegistry reads, and `IOSurface::getUnlockSeed`, added |
| `malum-kext/altra_machine.hpp`, `malum-xlate/machine_conf.py` | New: the machine's addresses and macOS drive, from `machines/NAME.conf` through the DeviceTree's `/chosen` |
| `malum-metal/rwa/malum_gpud.c`, `malum-metal/malum_gpu_proto.h`, `malum-metal/MalumV3DMetal.m` | Modified: `TARGET_ALTRA` added for llvmpipe, live pipelines, compute, mip levels and copies, a reader thread for requests, the frame copied on many cores, and a texture dump for comparing renderers (`MALUM_GPU_DUMP`); the Pi 5 plug-in stays byte-identical |
| `malum-metal/build_malum_metal.py` | Modified: `dispatch_apply` in the libSystem stub; the Pi 5 plug-in stays byte-identical |
| `malum-metal/malum_ycbcr.h`, `tests/test_ycbcr.c` | New: 10-bit video surfaces to RGB |
| `malum-metal/MalumAppMetal.m`, `malum-metal/malum_app_proto.h`, `malum-metal/rwa/malum_appd.c` | New: a Metal device for apps, with `TARGET_ALTRA` only. It records commands into memory shared with a renderer process for that app, which compiles new draws' shaders ahead on helper threads |
| `altra-gpu/pectin/` | Copied unmodified from [pectin](https://github.com/Cosmo/pectin) `0e524ef` (MIT, its LICENSE kept): the reflection of `[[stitchable]]` functions for CoreImage |
| `altra-gpu/pectin/amdgpu/` | From pectin's fork, `58abd00` (MIT): `tools/graphics/amdgpu` (`pectin-amdgpu`: posting, firmware load through the SMU, GFX ring and compute tests, power management with amdgpu's MIT powerplay fetched at build time) and `drivers/pci/atom_bios.*` (an adaptation of amdgpu's MIT `atom.c`). Changed: a macOS backend for the Astra's accelerator (`malum_iokit.h`, `IOKit.tbd`), a Linux backend through sysfs, `post`, `mirror`, `mirror-off` and `regs` commands, a refusal of chips other than Polaris 10 and 11 (amdgpu's PCI ID lists, in `pm/pectin_pm.h`), VMID 0's flat apertures moved above the host window in `gfx8.cpp`, and `build.sh` for both. `aco/` is pectin-aco (Metal kernels to gfx803), its build changed for the Astra's Linux |
| `altra-gpu/pectin/compiler/`, `v3d/`, `mesa/` | From pectin's fork, `58abd00` (MIT): air2nir, the fill and copy kernels' AIR, and the Mesa 26.3.2 patches pectin-aco builds with. Changed: air2nir also builds with LLVM 21. `mesa/patches/linux-u64.patch` is new |
| `altra-gpu/pectin/polaris/`, `metal/packaging/` | From pectin's fork, `58abd00` (MIT): `graphics/polaris` (the `PectinPolaris` compute-only Metal device, its test tool and llama.cpp notes) and `graphics/metal/packaging` (its arm64e slice tool). Changed: `device.m` includes from this tree, gives Apple's own processes no device (`PECTIN_POLARIS_SYSTEM`) and answers `targetDeviceArchitecture`; `llama.cpp/ggml-metal-device.patch` also carries the `GGML_METAL_SIMDGROUP_MM` switch its README describes (pi-round.sh's `llama-mm` step) and applies to llama.cpp `3e09b63`; `build.sh` is rewritten to build on the Astra's Linux with zig and lld, making the arm64e slice with Malum's converter from `malum-metal/build_malum_metal.py` instead of `slice.cpp`; `sdk/` is new, the Foundation, Metal and IOKit declarations and link stubs both programs need, written from Apple's documentation |
| `altra-gpu/` | New: builds that daemon for macOS with patched Mesa and HakiOS's AIR front end (MIT), and for Linux with radeonsi; and radeonsi for macOS on the RX 460 through `ac_pectin_drm.c`, `vram_fixup.c` and `mac_stubs.c` (MIT), tested by `test/si_probe.c`, `test/host_dma.c`, `test/vram_peek.c` and `test/rec_replay.c`. `mesa.patch` also keeps SIGBUS unblocked in Mesa's threads. `air.patch` also lets a render pipeline have no fragment function (depth and stencil only, as RenderBox fills icon paths), and `build.sh` re-applies it when it changes. `local.malum-polaris.plist` and `altra-setup/polaris-boot.sh` (MIT) start the card and its renderer at boot; `malum_gpud.c` flushes `MALUM_GPU_RECORD` at each present; `test/rec_replay.c` connects and writes as the plug-in does (non-blocking, retried), since blocking FIFO I/O hung on macOS here |
| `altra-setup/` | New: setup of the full system on the NVMe, and `usb_ethernet.c`, a user-space driver for the AX88179 (register facts from FreeBSD's `if_axge.c`, BSD-2-Clause). The steps follow Malum's `build_nvme_image.py`; `desktop.sh` makes an account that logs in automatically and turns off WebKit's JIT for it; `iconwarm.sh` draws every app icon once per renderer build, so icon services doesn't keep placeholders; setting the xART role from Linux is [pectin](https://github.com/Cosmo/pectin)'s idea (MIT) |
| Everything else except this README | Unmodified |

To see our changes to Malum's files, with the submodule checked out:

```bash
for d in malum-xlate malum-kext; do
  diff -r -x __pycache__ third_party/ProjectMalum/$d malum/$d | grep -v '^Only in third_party'
done
```

To run the tests (needs `gcc` on arm64 Linux): `cd malum && python3 -m unittest discover -s tests`.

When importing another file or a newer Malum version, copy it unmodified in its own commit, then change it in the next, and update this page.
