<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What could go upstream

Our changes in [malum/](../malum/README.md), sorted into general fixes, Altra support and local-only (ROADMAP, "Upstream to Project Malum and pectin"). Nothing in the "General" table has been offered yet, and sending any of it needs the owner's OK.

Compared on 2026-12-22 by reading the code; nothing was built or booted for this list:

| Tree | Commit |
|---|---|
| This repo | `8b0510a` |
| [Project Malum](https://github.com/Cam396/ProjectMalum) `main` | `f67b762` (our copies are from `4c51467`, some from `e7290ca`) |
| [pectin](https://github.com/Cosmo/pectin) | `fe76fc6` |
| [DarwinTV](https://github.com/elkir0/darwintv) | `be9fb79` (`tools/gpu/air` unchanged since our pin, `14c2b48`) |
| [Windfall](https://github.com/geerlingguy/windfall) `master` | `6200219` |
| Mesa `main` | fetched 2026-12-22 |

## General: could be offered now

| Change | Ours | Offer to | Why | Before sending |
|---|---|---|---|---|
| Stop the NVMe controller before freeing its queues when setup fails | `register_nvme()` in `nvme_bcm2712.cpp`: clear `CC`, wait for `CSTS.RDY` = 0, then `cleanup_driver()` | Malum, pectin | Both free the queues with the controller possibly still enabled, so a late completion can be written to freed memory. Malum: the "init/Identify failed" path. pectin: the same path | Make it unconditional (ours is under `TARGET_ALTRA`), boot a Pi 5 with an NVMe drive. The failure path itself has not been tested, here or there |
| Set `VTTBR_EL2` to 0 on every CPU and clear stale EL1 TLB entries | `el2_setup_cpu()` in `malum_el2.c` | Malum, pectin | Neither sets it. Its VMID tags EL1 TLB entries even without stage 2, is unknown after reset, and broadcast invalidations only reach CPUs with the same value ([KERNEL.md](KERNEL.md)) | Correct by the architecture, but no known Pi 5 failure: it may always reset to 0 there. On the Astra it was not the only cause of the M6 hang (`m6-smp8`). Boot a Pi 5 |
| Compile from a copy of the shader, so the disk cache finds every variant | `lp_bld_nir_soa.c` in Windfall's `radeonsi/mesa.patch` | Mesa (llvmpipe) | `main` still changes the shader that variants share | Rebase on `main`, run Mesa's own tests |
| Flush, don't wait, when a fragment shader samples an earlier pass | `lp_state_sampler.c`, same patch | Mesa (llvmpipe) | `main` still waits | As above; Mesa may want proof that scene order is guaranteed for shared resources |
| Imageblock size separate from the threadgroup size | `air_intrinsics.c`, `air_metal.c`, `nir_air.h` in Windfall's `radeonsi/air.patch` | DarwinTV | It still uses the threadgroup size | Split out of `air.patch`, which mixes it with radeonsi support |
| 16-bit image loads and stores on llvmpipe | `lp_image_16bit_instr()` in `air_metal.c`, same patch | DarwinTV | Halves stored to an image made invalid LLVM code | Same |

No pull request in either repo has the NVMe or `VTTBR_EL2` change: the head of every one, open or closed, was checked on 2026-12-22. pectin #25 changes the same NVMe driver but not its failure path. pectin once set `VTTBR_EL2` in an optional stage-2 mode, which its #30 removed.

The last four rows are in Windfall now, not in `malum/`; they are here because the roadmap listed them.

## Already upstream: drop our copy at the next Malum sync

| Change | Upstream |
|---|---|
| Up to 63 NVMe commands in flight, TRIM and flush in slots, sleeping waiters, retry after a reset, `malum_nvme_pollers` | Malum `648eb02`, `ed068ef`, `e3d8082`, `812f9a8` (from our Malum PR 38). Upstream moved the slots to `nvme_io_slots.hpp`, with a host test. pectin has its own, driven by interrupts |
| `tests/test_el1_simd.py`, `tests/el0_simd_probe.c` | Malum `09bf7af`, `64772d0`. The probe is identical; take upstream's test, which follows its new `fp_fast_emulate` |
| `-ffixed-x18` for kernel code | Malum `49f06a3`, pectin (`kernel/interfaces/build.py`). Already in our base, so `--altra` passes it twice |
| en0 as primary interface, `effective-production-status-ap`, `-engineering_sample_hide_status` | Malum `b576465`, `4c51467`; pectin has all three. `sysinfo_altra.cpp` stays, because en0 here is another driver's |
| Disabling `imagent`, `axassetsd` and `intelligenceflowd` | Malum's `build_nvme_image.py` (`IDLE_AGENTS`). `desktop.sh` still needs its own list, because we don't use that script |
| Setting the xART role | Malum's `apfs_xart.py`, from pectin. Ours edits a partition from Linux, theirs an image file |
| Mesa: thread barrier fix, `streaming-load-memcpy` labels | Fixed on Mesa `main` |

## No longer worth sending

- **The GPU daemon changes** (manifest lines cut at 48 words, pipelines without a label, compute kernels, mip levels, image block sizes). Malum doesn't build `malum_gpud` any more, and its `malum-metal/README.md` says not to start it. Ours lives on in Windfall.
- **Skipping swaps of an unchanged frame** in `iomfb_pi5.cpp`. Malum replaced that file with `display_bcm2712.cpp`, which already returns early when the picture on screen is swapped again.

## Altra support: only if Malum wants the target

It would go as one series, not as small fixes. Each part builds only with `TARGET_ALTRA` or `--altra`.

| Part | Files |
|---|---|
| EL2 stub: handoff from the loader, GICv3 virtual interrupts, CPU IDs by redistributor, 128 CPUs, watchdog sampler | `malum_el2.c`, `malum_el2.S`, `malum_handoff.h` |
| Packer, machine config, more than 32 CPUs | `pack_altra.py`, `machine_conf.py`, `xnu_cpus.py`, `tests/test_pack_altra.py` |
| Kext build and entry | `build_malum_kext.py`, `malum_pi5_entry.cpp`, `malum_platform.hpp`, `altra_machine.hpp`, `gen_vma2_kpi.py`, `vma2_kpi.hpp` |
| NVMe: finding the drive by ECAM, the SMMU check, No Snoop off instead of cache maintenance | `nvme_bcm2712.cpp` |
| USB through Apple's driver on a cache-coherent controller | `usb_altra.cpp`, `apple_usb_patches.py` |
| Display and GPU | `graphics_altra.cpp`, `display_altra.hpp`, `gpu_pci_altra.*`, `kext_lock_altra.hpp`, `iomfb_pi5.cpp` |
| System information | `sysinfo_altra.cpp` |

`xnu_cpus.py` (moves XNU's per-CPU arrays) is the part another machine with more than 32 cores could use as it is. It holds offsets for build 26B131 only.

## Local-only

- `altra-setup/setup.sh`, `desktop.sh`, `polaris-boot.sh`, `build-tools.sh`, `set_xart_role.py`, `libSystem.tbd`: our install and boot steps. Malum has its own installer.
- `altra-setup/iconwarm.sh`: works around our renderer's cold shader cache.
- `altra-setup/usb_ethernet.c`: the AX88179 driver. It isn't tied to the Altra, but neither project needs it on a Pi 5, and it is still being debugged (USB drops). Look again once it is stable.
- `altra-gpu/`: the llvmpipe build and its launchd jobs.
- The one-drive serial check in `nvme_bcm2712.cpp`: it protects this machine's Linux drive.
- The Neoverse N1 tuning in `mesa.patch`.

## Our open pectin pull requests

Open on 2026-12-22, compared with pectin `main` at `fe76fc6`:

| PR | State | Next step |
|---|---|---|
| #22 USB startup keystore | The main commit is on `main`; the second, "Show a failed keystore as persistent-readonly in PectinNVMode", was not found there as the same patch | Check whether it is still wanted; if so, a new small PR |
| #24 Geekbench Browser | All on `main`, in separate commits | Close |
| #25 63 NVMe commands in flight | `main` has its own version, driven by interrupts | Close, after a look for anything it still lacks |
| #31 Slot for add-on drivers | Not on `main`; Windfall's Pi 5 package needs it. Malum's counterpart is its PR 46 | Wait for review |

## Suggested order

1. The NVMe teardown fix to Malum, then pectin: smallest, and the reason is plain from the code.
2. `VTTBR_EL2` to both, described as a precaution.
3. The two llvmpipe changes to Mesa, and the two DarwinTV ones.
4. Altra support: ask Malum first whether it wants the target.
