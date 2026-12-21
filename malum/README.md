# Malum files for the Altra

The parts of [Project Malum](https://github.com/Cam396/ProjectMalum) this repo builds, plus the Altra target. Nothing here is sent to Malum.

- **Source:** `d8c6711` on Malum's `main` (2026-12-20), imported byte for byte in its own commit, at the same relative paths. Files Malum has since replaced or deleted, which the Altra still uses, stay at `e7290ca` (2026-12-15), as the table says.
- **License:** MIT, © 2026 cam396 ([LICENSE](LICENSE)). Our additions here are MIT too.

| File | Status |
|---|---|
| `malum-xlate/malum_el2.c`, `malum-xlate/malum_el2.S` | Modified: `TARGET_ALTRA` added; Pi 5 and QEMU builds stay byte-identical |
| `tests/test_el1_simd.py`, `tests/el0_simd_probe.c` | New: Malum's emulation of FJCVTZS, SHA-3 and FRINT32/64 on the saved registers (`el0_translate.h`, which the Altra now uses unmodified) against exact models of the Arm pseudocode, on the host and on macOS. Two differences are skipped as Malum's: it ignores FPCR.FZ, and gives FJCVTZS of a value in (−2³¹−1, −2³¹) IOC, not IXC |
| `malum-xlate/malum_handoff.h`, `malum-xlate/pack_altra.py`, `malum-xlate/xnu_cpus.py`, `tests/test_pack_altra.py` | New |
| `malum-kext/nvme_bcm2712.cpp`, `malum-kext/malum_pi5_entry.cpp`, `malum-kext/malum_platform.hpp` | Modified: `TARGET_ALTRA` added. It builds only the NVMe driver, for one drive serial, with up to 63 commands in flight in slots and No Snoop off; TRIM goes through a slot too. The entry also sets the trap census' shim flags, which Malum's EL1 shim reads. Pi 5 objects stay byte-identical |
| `malum-kext/build_malum_kext.py` | Modified: `--altra` added, which also reserves x18, builds the Altra's sources plus Malum's NVMe SMART, boot device, OSMetaClass lock, trap census and status ones, and skips the Pi 5 Bluetooth's `sysctl_hv_vmm_present` hook |
| `malum-kext/apple_usb_patches.py` | Modified: `altra` option, which skips the Pi 5's DMA and cache hooks |
| `malum-kext/iomfb_pi5.cpp` | At `e7290ca`; Malum replaced it with `display_bcm2712.cpp` in `d8c6711`. Modified: no Pi firmware calls with `TARGET_ALTRA`, and a swap of the same surface with the same unlock seed and cursor is skipped, and a frame the RX 460 page-flips is not composed for VGA |
| `malum-kext/graphics_altra.cpp` | New: RAM screen copied to the VGA, and the accelerator for the Metal plug-in. Follows Malum's `display_bcm2712.cpp` and `malum_v3d_service.cpp` |
| `malum-kext/kext_lock_altra.hpp` | New: the OSKext lock guard `graphics_altra.cpp` had, shared with `polaris_accel.cpp`. It takes Malum's `kpi_OSKext_sKextLock`, which `osmetaclass_lock.cpp` now also takes around class registration; the lock is recursive |
| `malum-kext/sysinfo_altra.cpp` | New: sets `effective-production-status-ap` to 1 in `/chosen` (boot-arg `malum_devfused=1` keeps the booted 0) and `IOPrimaryInterface` on en0, so Geekbench Browser keeps the Astra's results; `pack_altra.py` also always boots with `-engineering_sample_hide_status`. Same idea as Project Malum `b576465` for the Pi 5, written for the Astra |
| `malum-kext/usb_altra.cpp` | New: the Astra's USB controller for Apple's driver. The method is Malum's `docs/APPLE-USB-STACK.md` |
| `malum-kext/gpu_pci_altra.cpp`, `gpu_pci_altra.hpp` | New: lists the PCIe GPU as 00:01.0 on that bridge, from a read-only copy of its config space, and names its slot for System Information. Then it checks the GPU's BARs against the machine config, turns on memory decode, copies the option ROM and publishes the accelerator |
| `windfall/` | Submodule: [Windfall](https://github.com/geerlingguy/windfall) (MIT), the Polaris driver shared with Pectin on the Pi 5, which replaced our copies of pectin's `polaris_accel.*`, `pectin-amdgpu`, pectin-aco, the `PectinPolaris` Metal device and the radeonsi winsys (`altra-gpu/pectin/`, `ac_pectin_drm.c`, `vram_fixup.c`, `mac_stubs.c`, `air.patch`, `mesa.patch` and their tests), as its `docs/MALUM-HANDOFF.md` describes. The kext builds `windfall/kernel/windfall_accel.cpp` with `windfall/hosts/malum/windfall_host_impl.hpp`; `astra-polaris build` runs Windfall's `amdgpu/build.sh malum`, `aco/build.sh` and `metal/build-zig.sh`; `altra-gpu/build.sh` takes the radeonsi files from `windfall/radeonsi/` |
| `malum-kext/display_altra.hpp` | New (MIT): the declarations of `graphics_altra.cpp`'s display functions that Windfall's glue and `iomfb_pi5.cpp` call, which `polaris_accel.hpp` held |
| `malum-kext/gen_vma2_kpi.py`, `malum-kext/vma2_kpi.hpp` | Modified: DeviceTree and IORegistry property reads and `IOSurface::getUnlockSeed` added, at the end of the table so the synthetic Pi 5 build keeps its addresses |
| `malum-kext/altra_machine.hpp`, `malum-xlate/machine_conf.py` | New: the machine's addresses and macOS drive, from `machines/NAME.conf` through the DeviceTree's `/chosen` |
| `malum-metal/rwa/malum_gpud.c`, `malum-metal/malum_gpu_proto.h`, `malum-metal/MalumAltraMetal.m` | Modified: `TARGET_ALTRA` added for llvmpipe, live pipelines, compute, mip levels and copies, a reader thread for requests, the frame copied on many cores, and a texture dump for comparing renderers (`MALUM_GPU_DUMP`). `MalumAltraMetal.m` is Malum's `MalumV3DMetal.m` at `e7290ca`, with `v3d71_hw_engine.h` and `v3d71_shaders_gen.h`: Malum's `d8c6711` plug-in drives the V3D directly and no longer uses the renderer daemon |
| `malum-metal/build_altra_metal.py` | Malum's `build_malum_metal.py` at `e7290ca`. Modified: `dispatch_apply` in the libSystem stub, and it builds `MalumAltraMetal.m` |
| `malum-metal/malum_ycbcr.h`, `tests/test_ycbcr.c` | New: 10-bit video surfaces to RGB |
| `malum-metal/MalumAppMetal.m`, `malum-metal/malum_app_proto.h`, `malum-metal/rwa/malum_appd.c` | New: a Metal device for apps, with `TARGET_ALTRA` only. It records commands into memory shared with a renderer process for that app, which compiles new draws' shaders ahead on helper threads |
| `altra-gpu/` | New: builds that daemon for macOS with patched Mesa and HakiOS's AIR front end (MIT), and for Linux with radeonsi; and radeonsi for macOS on the RX 460 with Windfall's winsys (`windfall/radeonsi/`); `build.sh` re-applies Windfall's `air.patch` when it changes. `local.malum-polaris.plist` and `altra-setup/polaris-boot.sh` (MIT) start the card and its renderer at boot; `malum_gpud.c` flushes `MALUM_GPU_RECORD` at each present |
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
