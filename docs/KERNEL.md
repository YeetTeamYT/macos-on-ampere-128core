<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# vma2 kernelcache notes (26B131)

Static analysis of the kernelcache that Malum's `extract_ipsw.py` takes from `UniversalMac_27.2.1_26B131_Restore.ipsw`. The patches described here have been booted on the Astra. Addresses are unslid kernel virtual addresses; file offset = address - `0xfffffe0007004000`.

## Physical address size: needs a patch

XNU sets `TCR_EL1` to a constant, `0x000800226511a511`. Its IPS field (bits 34:32) is `0b010`, a 40-bit physical address limit. The Astra's main DRAM starts at `0x80000000000` (44 bits), the GIC and UART at `0x100000000000` and up (45 bits), and ECAM reaches the top of 46 bits. Mapping any of them would raise an address size fault.

The CPU supports 48 bits (`ID_AA64MMFR0_EL1.PARange` = 5). XNU reads that register at this point but tests only the ASID size. Changing IPS to `0b101` (48 bits) takes three edits:

| Address | Original | Patched |
|---|---|---|
| `0xfffffe0009ed4290` | `f2c00441` (`movk x1, #0x22, lsl #32`) | `f2c004a1` (`movk x1, #0x25, lsl #32`) |
| `0xfffffe00078a4700` | `0x000800226511a511` | `0x000800256511a511` |
| `0xfffffe00078a4778` | `0x000800226511a511` | `0x000800256511a511` |

The two data words matter because the kernel compares `TCR_EL1` with a stored value on address space switches and reloads it if they differ. A scan of all of `__TEXT_EXEC` and every aligned data word found no other copies.

Booted in `m2-stub1-20261216-181316`: XNU issued an `hvc` from a kernel virtual address, so its MMU was on with its code above `0x80000000000`. Its UART and GIC mappings above `0x100000000000` work too (`m3-vgic1-20261216-202610`).

Other possible limits checked:

- The early page table code masks block addresses to 48 bits.
- Code that appears to read addresses from page table entries keeps 46 bits. The highest Astra address, the end of ECAM segment 0, is exactly 2^46, so everything fits.
- The 40- to 42-bit masks inspected round allocation sizes. The 26-bit field extracts are Poly1305.

Not ruled out: limits in tables or shifts this scan doesn't recognize, and drivers that assume 40-bit DMA.

## Console: PL011 setup must be skipped

XNU's PL011 init (`0xfffffe000a7f9a24`) writes only UARTCR (`0x30`) and UARTLCR_H (`0x2c`). The Astra's console is an SBSA UART, which has neither register. `pack_altra.py` makes the function return at once. Output then continued past this point (`m3-watch4-20261216-201355`).

## Interrupts: Group 0 goes through EL2

XNU takes its timer as a GIC Group 0 FIQ and writes `ICC_BPR0_EL1` and `ICC_IGRPEN0_EL1`. On Altra, Group 0 belongs to the EL3 firmware, and XNU stopped there. The EL2 stub sets `HCR_EL2.IMO` and `FMO`, so XNU uses the CPU's virtual GIC interface, and passes each physical interrupt on through a list register. With that, XNU printed its first console output (`m3-vgic1-20261216-202610`).

## Hypervisor devices at fixed addresses

`AppleVirtualPlatform` maps `0x30010000`, `0x4ffff8` and registers from `0x400000`, where Apple's hypervisor puts devices. On Altra the first read raised an SError. `pack_altra.py` makes all three functions return their "mapping failed" value.

## CPU limit: 32 at most

`cpu_to_processor()` indexes a table at `0xfffffe000abe5a58` with 16-byte entries. The next variable the code references is `0x200` bytes later, so the table holds at most 32 entries. All 32 work (`m6-smp32-plain-20261216-235630`). Using more of the Altra's 128 cores would mean enlarging this and every other per-CPU array, not just passing `cpus=`; see M11 in [ROADMAP.md](../ROADMAP.md).

### Beyond 32 (M11 research)

Facts from reading Apple's published xnu (APSL-2.0, read only, nothing copied). Apple has not published the source of the kernel we boot: it reports `xnu-13432.41.4`, and the newest tag in [apple-oss-distributions/xnu](https://github.com/apple-oss-distributions/xnu) is `xnu-12377.121.6` (macOS 26), checked 2026-12-18. The structure below is from 12377 and probably still holds.

- Our kernelcache is the `VMAPPLE` board configuration: `MAX_CPUS` 32, "limited by CPU copy window size and cpu checkin mask" (`pexpert/pexpert/arm64/board_config.h`). Other configurations go to 36 (T6050).
- **Hard ceiling 64:** the scheduler's CPU sets are one 64-bit word (`cpumap_t` is a `bitmap_t`, `uint64_t`), and `osfmk/kern/processor.h` asserts `MAX_CPUS <= 64`. No configuration can go past 64 without rewriting the scheduler.
- Copy windows: 4 pages per CPU at the top of kernel space (`CPUWINDOWS_BASE` and `CPUWINDOWS_TOP` in `osfmk/arm/cpu_data_internal.h`): 2 MiB for 32 CPUs, 4 MiB for 64. What sits above the 32-CPU range in this kernel is not checked yet.
- About 26 static arrays and bitmaps are sized by `MAX_CPUS`, in about 16 files (scheduler, SMR, zalloc, recount, pmap, CPU data), on top of loop bounds compiled in as constants.

So more than 32 in this kernel means binary patches that grow every one of those to 64, and moving the copy windows, without source for this exact build. The best case is 64 cores, and a missed array corrupts memory silently. Our own kernel build isn't possible either: a macOS 26 xnu does not match macOS 27's prelinked kexts.

**The other path:** leave macOS on 32 cores and give the other 96 to a second OS that works for it. The EL2 stub already starts CPUs with PSCI `CPU_ON` and runs macOS without stage 2 translation. It could start the other 96 cores itself into a small Linux running from RAM (no disks), with stage 2 turned on for those cores only, so that Linux can't touch macOS's memory and its GIC distributor writes can be trapped. Each side keeps its own redistributors, so timers and interrupts between CPUs don't collide. The app renderers already take Metal commands from shared memory (`malum-metal/MalumAppMetal.m`); with that memory shared between the two sides, they could run on Linux with 96 cores instead of competing with apps for macOS's 32. That needs the renderer (`malum-metal/rwa/malum_appd.c` and its Mesa) built for Linux, where Mesa's llvmpipe already runs. The effect is measurable: icon warm-up time and frame times, renderers inside macOS against renderers on the other cores. The renderer already has a Linux half, which exists to test it without macOS: it maps its command and texture memory from files and waits on futexes (`malum-metal/rwa/malum_appd.c`). Across two operating systems that becomes:

- **Memory:** one physical window mapped by both. On macOS, the Metal plug-in's command buffers, textures and drawables would have to live in it, not in ordinary IOSurfaces, which are not physically contiguous. This is the largest unknown.
- **Wakeups:** futexes and `os_sync` waits don't cross operating systems. With 96 spare cores the renderer side can poll; the macOS side needs an interrupt sent through the stub, or a polling thread.
- **The partition:** stage 2 for those cores; the stub emulating the GIC distributor registers Linux touches at start (it turns the distributor off to configure it, which would stop macOS's interrupts); and the stub trapping PSCI `SYSTEM_RESET` and `SYSTEM_OFF` (`HCR_EL2.TSC`), so Linux cannot restart the machine. Linux would boot from a DeviceTree of our own, not the firmware's ACPI tables, which describe the whole machine, and log to memory, because macOS has the UART.

## CPU identity: redistributor index

The kernel matches the running CPU to its DeviceTree entry on `MPIDR_EL1[15:0]` (for example at `0xfffffe000a0ab028`), the reset path uses only bits 7:0 (`0xfffffe0009ed0410`), and the GIC driver matches redistributors on 16 bits (`0xfffffe000a7f7b24`). Altra cores differ in Aff2 (bits 23:16), so those bits repeat.

The stub therefore gives each CPU the index of its redistributor (0-127; the boot CPU is 36) through `VMPIDR_EL2`, and the DeviceTree uses the same IDs. EL2 reads each redistributor's `GICR_TYPER` to turn an ID back into the real MPIDR for PSCI `CPU_ON` and for interrupts between CPUs, whose register writes it traps. Three patches make the GIC driver compute a redistributor's address from the ID instead of searching by affinity (`GICR_PATCHES` in `pack_altra.py`).

Two more things each CPU needs:

- The same `VTTBR_EL2.VMID`. It tags TLB entries even without stage 2 translation and is unknown after reset, and broadcast TLB invalidations only reach CPUs with the same value.
- Clean caches for the data it reads before turning its MMU on, so the stub cleans that data before each `CPU_ON`.

Booted with 4, 8, 16 and 32 CPUs (`m6-smp32-plain-20261216-235630`).

## Reading a program that has run shows translated code

Malum rewrites PAC instructions in user code pages as they run, in the page cache. `md5` of such a file then differs from the disk, and copying it writes the translated code, which no longer matches its signature. Seen with `find`, `sort`, `dyld` and others (`m7-setup1-20261217-023612`). Copy programs from volumes nothing has run from.

## Screen: text mode, device memory

The loader copies UEFI's graphics mode (GOP) into `boot_args.Video`; on the Astra that is the BMC chip's VGA, 1920x1080. XNU's console choice (`0xfffffe000a7f8ed0`) starts in text mode only if `display` is 0. `serial=3` still sends the console to the UART; `astra-pack --screen` uses `serial=2`, which draws it on the screen and keeps typing on the UART.

`initialize_screen` maps the framebuffer write-combining. On the Astra that left wrong pixels all over the screen (`vga-console3-20261217-015400`). `SCREEN_PATCHES` asks for a device mapping instead.

## Registering IOKit classes: take OSKext's lock first

`OSMetaClass::postModLoad` (`0xfffffe000a659fbc`) looks up the kext while it still holds the lock `preModLoad` took, and the lookup (`0xfffffe000a683380`) takes OSKext's lock (`0xfffffe000ac7cb08`). Kext loading takes the two in the other order. Our NVMe driver registers its classes while other kexts load, so with several CPUs three of five boots hung right after its "Online!" line. It now takes OSKext's lock first. [pectin](https://github.com/Cosmo/pectin) found this on the Pi 5.

## x18 belongs to XNU

XNU's exception code sets x18 to 0 (`0xfffffe0009ece53c`), so any interrupt or page fault can change it. Code in the kernel must be compiled with `-ffixed-x18`. Without it, our display driver lost a loop counter and panicked (`desktop2-20261217-060551`, `desktop3-20261217-061622`).

## Displays: counted in the device tree

`IOMobileFramebuffer.framework` waits for as many displays as `arm-io` has children with `device_type` `display-subsystem` or `ext-display-subsystem`. With none, WindowServer runs without a display even though our framebuffer service is there. `pack_altra.py --desktop` adds one, as Malum does for the Pi 5.

## Drivers

- **GIC:** `AppleARMGICv3` matches `ARM,gicv3`.
- **PCIe:** `AppleVirtualPlatformPCIE` matches `pcie,vmapple1`.
- **USB:** Apple's own stack (`AppleUSBXHCIPCI`) runs the Astra's controller, with Malum's method: the `pcie,vmapple1` bridge gets an emulated config space with one function (`malum-kext/usb_altra.cpp`). `AppleVirtualPlatformPCIEMSIController` panics without an MSI frame, so it gets a page that looks like one. No interrupt from the controller reaches XNU, so the kext raises INTID 148 every millisecond.
- **USB Ethernet:** no driver for the AX88179. `altra-setup/usb_ethernet.c` drives it from user space through IOUSBHost, and passes frames to a virtual interface pair (`feth0`, `feth1`) through BPF. macOS doesn't count `feth0` as a network service, so the driver itself asks for DHCP, and asks again when macOS drops the address.
- **Display:** `malum-kext/iomfb_pi5.cpp` (Malum) speaks WindowServer's protocol, as a subclass of Apple's `IOMobileFramebufferLegacy`. On the Astra it draws into RAM, and `graphics_altra.cpp` copies the pixels that changed to the VGA.
- **GPU:** none. `graphics_altra.cpp` publishes an accelerator whose only job is to make Metal load Malum's plug-in, which draws on the CPU.
- **NVMe:** no driver personality matches an NVMe device or PCI class `0x0108`. We build Malum's `malum-kext/nvme_bcm2712.cpp` for Altra. It is injected into unused kext space and started from `bsd_init`, just before XNU looks for its root device. It polls, and starts only if the SMMU passes DMA through and the drive has the macOS drive's serial.
