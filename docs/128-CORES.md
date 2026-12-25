<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 128 cores

**Status: experimental, untested on hardware.** Everything on this page is based on static analysis of the 26B131 kernelcache and on the tested 126-core patch. No 128-CPU boot has been captured yet. The highest tested configuration remains 126 CPUs ([KERNEL.md](KERNEL.md#past-64-a-second-processor-set)); 64 is still the default.

Using all 128 cores of the Ampere Altra Max on macOS 27.2.1 (26B131) takes two changes to the vma2 kernelcache:

1. the existing second processor set, which works around the scheduler's 64-bit CPU masks and has booted at 126 CPUs; and
2. a binary patch that converts the kernel's paravirtualized (PV) ticket locks to non-PV ticket encoding, so the ticket counters are no longer limited to 7 bits.

## Why 126 was the limit

The scheduler's CPU masks are one 64-bit word. `malum-xlate/xnu_psets.py` already handles that by giving the kernel a second processor set: CPUs 0 to 63 live in set 0, and CPUs 64 and up live in set 1, so two CPUs that share a bit are never in the same mask.

The remaining ceiling is in the kernel's ticket locks. Apple compiles this kernel with `CONFIG_PV_TICKET`, which uses 7 bits of each 8-bit ticket counter for waiters and reserves the low bit as a PV wait flag. A 7-bit counter has 128 values, so at most 127 CPUs can hold distinct tickets; the tested patch stops at 126 for margin.

## What PV ticket encoding is

A ticket lock hands out numbered tickets and lets each waiter spin until its ticket is called. XNU stores the two counters (the ticket being served and the next ticket to issue) in the two bytes of one 16-bit word, `tcurnext`.

With `CONFIG_PV_TICKET` enabled, the compiled code uses:

- `HW_LCK_TICKET_LOCK_INCREMENT = 2`: each ticket increments by 2 rather than 1.
- `PVWAITFLAG = 1`: bit 0 of each byte is a wait flag, not part of the ticket number.
- Ticket comparisons mask off bit 0 (`& 0xfe`), unlocks add 2, a new ticket adds `0x200` to the 16-bit word, and `init_locked` initializes the new ticket count to 2.

That leaves 7 bits per counter. With 128 CPUs, ticket numbers alias before every CPU has a distinct ticket; under contention, a lock can then be granted twice or stall.

The PV wait flag exists so the kernel can ask the hypervisor to wait for the lock instead of spinning. On this port the EL2 stub does not offer that hypervisor call, and the kernel's PV wait mask is a single 64-bit word.

## Why `has_lock_pv = 0` was not enough

`xnu_psets.py` already patches `has_lock_pv` to 0 (the store at `0xfffffe000a849298`). That only disables the runtime branch that would call the hypervisor's wait function and makes the PV-only branches unreachable. The compiled lock code still uses the PV constants: increment 2, comparisons masked with `0xfe`, unlock `+2`, `tcurnext +0x200`, and `init_locked` with `nticket = 2`. With those constants, a 128th CPU still runs out of ticket values.

## Converting the binary to non-PV ticket encoding

The 128-core patch changes the compiled lock code to match a kernel built with `CONFIG_PV_TICKET` disabled, as the source fork does in `xnu-12377`:

- ticket increment becomes 1;
- ticket comparisons use the full byte (`0xff`) instead of `0xfe`;
- unlock adds 1 instead of 2;
- a new ticket adds `0x100` to `tcurnext` instead of `0x200`;
- `init_locked` sets `nticket = 1` instead of 2;
- the PV wait-flag clear branch is replaced with a NOP, because it must not run when non-PV ticket numbers can be odd.

There are 54 patch sites in total. Addresses below are unslid kernel virtual addresses; file offset = address - `0xfffffe0007004000`.

| Change | PV encoding | Non-PV encoding | Count | Sites |
|---|---|---|---:|---|
| Inline lock increment word | `movz w, #0x2000000` | `movz w, #0x1000000` | 13 | `0xfffffe0009ed592c`, `0xfffffe0009f45dcc`, `0xfffffe0009f46260`, `0xfffffe0009f462c4`, `0xfffffe0009f4634c`, `0xfffffe0009f463f4`, `0xfffffe0009f465c8`, `0xfffffe0009fa6b7c`, `0xfffffe0009fa6dec`, `0xfffffe0009fa7088`, `0xfffffe0009fa785c`, `0xfffffe0009fa7a58`, `0xfffffe0009fa7d84` |
| Inlined `init_locked` new-ticket count | `movk ..., #0x200, lsl #16` | `movk ..., #0x100, lsl #16` | 5 | `0xfffffe0009f05708`, `0xfffffe0009f0afe0`, `0xfffffe0009f0b190`, `0xfffffe0009f6cfa4`, `0xfffffe0009f996c8` |
| `tcurnext` CAS add | `#0x200` | `#0x100` | 2 | `0xfffffe0009f46474`, `0xfffffe0009f46520` |
| Unlock byte add | `#2` | `#1` | 7 | `0xfffffe0009f45e3c`, `0xfffffe0009f46080`, `0xfffffe0009f46714`, `0xfffffe0009f4679c`, `0xfffffe0009f46840`, `0xfffffe0009f46b88`, `0xfffffe0009f46c04` |
| 16-bit ticket helper increment (`ldaddah`) | `mov #0x200` | `mov #0x100` | 1 | `0xfffffe0009f4694c` |
| Ticket masks in lock code | `#0xfe` | `#0xff` | 8 | `0xfffffe0009f45d88`, `0xfffffe0009f45ddc`, `0xfffffe0009f46270`, `0xfffffe0009f462d4`, `0xfffffe0009f46468`, `0xfffffe0009f46514`, `0xfffffe0009f46660`, `0xfffffe0009f46958` |
| Inlined `equal_tickets` masks outside lock code | `#0xfe` | `#0xff` | 15 | `0xfffffe0009ee489c`, `0xfffffe0009ee4914`, `0xfffffe0009ee4940`, `0xfffffe0009f094c4`, `0xfffffe0009f09970`, `0xfffffe0009f099b4`, `0xfffffe0009f9c0ac`, `0xfffffe0009f9c128`, `0xfffffe0009f9c278`, `0xfffffe0009f9c418`, `0xfffffe000a024814`, `0xfffffe000a024a3c`, `0xfffffe000a0ad164`, `0xfffffe000a0ad404`, `0xfffffe000a473d60` |
| Contended equal-ticket compare | `cmp w, #2` | `cmp w, #1` | 2 | `0xfffffe0009f45f78`, `0xfffffe0009f469fc` |
| PV wait-flag clear branch | `tbnz w23, #0x10, ...` | NOP | 1 | `0xfffffe0009f45ff8` |

The 16-bit ticket helper (around `0xfffffe0009f4694c`) is used by waitq and other callers that operate on a 16-bit `tcurnext` with `ldaddah`; its increment, mask, contended compare, and two unlock adds are in the table. The 15 inlined `equal_tickets` masks are outside the lock functions, in waitq, thread, scheduler and global-lock checks that read the same 16-bit word. PV-only paths that run only when `lck_is_pv` is set (around `0xfffffe0009f45ea0`, `0xfffffe0009f46090`, `0xfffffe0009f4621c`, `0xfffffe0009f46760`, `0xfffffe0009f467ec`, `0xfffffe0009f468a8`) are unreachable once `has_lock_pv = 0`; they are left as they are.

The 54-site patch lives in `malum-xlate/xnu_ticket.py` as `TICKET_PATCHES`, with old-instruction validation at every site. `xnu_psets.patch_psets()` applies it automatically when `cpus > 127` (only 128 is accepted; 126 and lower outputs are unchanged).

## How 128 works with the two-pset patch

The two-pset patch and the packer already reserve room for 128 CPUs:

- `xnu_psets.py` sets `MAX_CPUS = 128`, with `CAPACITY = 128` and `MASK_BITS = 64`. `xnu_cpus.CAPACITY` stays 64 because its one-set arrays sized for 128 need 59,904 B and the freed half of `internal_call_storage` is 49,152 B; `xnu_psets.py` lays out the 128-CPU arrays in the freed pool and half of the kernel message buffer (pool slack `0xA10` bytes, message-buffer slack `0x412c` bytes).
- `pack_altra.py` decouples `MASK_BITS = 64`, `XNU_MAX_CPUS = 128` and `DEFAULT_CPUS = 64`; `pset_split()` splits when `cpus > MASK_BITS`, so `--cpus 128` uses the two-set path while the default stays 64 and `--cpus 64 --pset-split 32` still tests the second set with no shared bits.
- CPUs 0 to 63 go in processor set 0 and CPUs 64 to 127 go in set 1. Each set's CPU masks stay one 64-bit word; CPU 127 is bit 63 of set 1, with no off-by-one in the moved arrays, `processor_array`, `CpuDataEntries`, reset handler, bootstrap loop, or the 118-instruction detour code (472 bytes in a 4 KiB page).
- Copy windows remain 3 per CPU for 128 CPUs in 6 MiB, at `0xfffffecfff600000 + (index << 21 | cpu << 14)`, ending at `0xfffffecfffc00000`.
- The EL2 stub and DeviceTree already handle 128 slots: `MAX_CPUS = 128`, per-CPU arrays sized for 128, 128 4 KiB stacks, `VMPIDR` IDs 0 to 127, PSCI target mask `0xff`, 128 GIC redistributor frames, `XNU_CPU_SLOTS = 128u`, and 128 CPU nodes. `cpu_ids(128)` returns all 0 to 127 once, boot frame 36 first.
- With non-PV encoding, waiters spin on the lock word in guest memory; there is no PV wait mask to widen, and `has_lock_pv = 0` keeps the hypervisor wait call disabled.
- `--watch` works up to 127 CPUs; it is rejected at 128 because every core runs XNU, so the EL2 stub has no spare CPU for its sampler.

## Caveats

- **Untested on hardware.** No 128-CPU boot log exists yet. 126 CPUs remain the highest tested configuration. Treat `--cpus 128` as experimental until a boot and stress log are linked from [BRINGUP-LOG.md](BRINGUP-LOG.md).
- **Static analysis and offline validation only.** The 54-site map and validator pass, and the packer applies the patch at 128, but a missed lock, unlock, or initialization site can cause a hang, a double grant, or a panic under contention.
- **Global CPU masks are still one word.** The online and recommended masks (`pcs`), the cluster `cpu_mask` and the offline-state map are 64-bit. At 126 CPUs they already collide for 62 of 64 bits; at 128 CPUs, CPU n and CPU n + 64 share bit n for all 64 bits. All CPUs must stay powered on and recommended; CPU hotplug, offlining and perfcontrol are not supported. An explicit `cpumask=` boot argument is also still 64-bit (CPUs 64 and up follow bit 63); the packer uses `cpus=`.
- **Three `processor_array` lookups are unpatched.** `0xfffffe0009f5a9c4`, `0xfffffe0009f5f0c0` and `0xfffffe0009f66e18` are tied to global or per-CPU masks rather than pset-local masks. They were exercised at 126 and are not proven 128 blockers, but they deserve review.
- **Sleep, long uptime, and most apps are untested.** The 126-core configuration has not been tested with sleep or beyond about 2 hours of uptime; 128 is less tested still.
- **No performance claim yet.** At 126 CPUs, some work inside the kernel is slower than at 64, and first touches of new memory are slower. There is no measurement showing that 128 is faster than 126. The default remains 64.
- **No Apple binaries are included.** You supply your own `UniversalMac_27.2.1_26B131_Restore.ipsw`; this repository ships only scripts and documentation.

## Offline validation

`validate_ticket_patch.py` checks the 54-site map against the 26B131 kernelcache. Results so far:

- On the raw `kernelcache.release.vma2.macho` and on the translated `vma2_arm64.img`: all 54 old instruction words match, all 54 new words disassemble as expected, 54 words (80 bytes) change and no other byte changes, and the post-patch `__TEXT_EXEC` audit finds no remaining executed-path PV constants (the known PV-only/unreachable paths are whitelisted).
- It also applies cleanly on top of the image produced by `patch_kernel(..., 128)`, so the two patch sets do not overlap.
- End-to-end on the translated `vma2_arm64.img`: `patch_psets(src, 128)` applies all 54 ticket sites, while `patch_psets(src, 126)` leaves them old; 126 and 65 outputs are unchanged.
- `python3 -m unittest tests.test_pack_altra`: 42 of 42 pass, including the new ticket tests. The full suite has 119 passes, 8 pre-existing errors (missing `malum_pack` in `test_appledt_nvram.py`), 19 skipped (missing qemu or liblzfse) and 0 failures.

No hardware boot has been run at 128 CPUs.

See [KERNEL.md](KERNEL.md#past-64-a-second-processor-set) for the 126-core patch, [HPL.md](HPL.md) and [BENCHMARKS.md](BENCHMARKS.md) for the 64- versus 126-core measurements, and `malum/malum-xlate/xnu_psets.py` for the two-pset implementation.
