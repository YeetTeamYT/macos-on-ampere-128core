# Boot flow

```
UEFI firmware
  └─ BootNext → EFI/malum/MalumAmpere.efi        (this repo, loader/)
       1. read the header of EFI/malum/payload.bin; if there is no payload, print the inventory instead
       2. refuse to boot unless ACPI and the CPU match the payload's board values
       3. reserve the memory the payload fills and read each segment to its physical address
       4. check that the rest of XNU's memory becomes free, ExitBootServices(), clean the caches, MMU off
       5. jump to the EL2 stub at EL2, x0 = handoff struct
  └─ Malum EL2 stub (TARGET_ALTRA)                (this repo, malum/malum-xlate/malum_el2.c)
       HCR_EL2.VM=0, print the registers, set up the virtual GIC interface, drop to EL1
  └─ XNU vma2 (translated arm64e → v8.2)          (this repo, malum/malum-xlate/)
```

`payload.bin` comes from `malum/malum-xlate/pack_altra.py`: EL2 stub, handoff struct, TrustCache, kernelcache, Apple DeviceTree and `boot_args`, all at fixed physical addresses from `0x80100000000`. The packer writes the DeviceTree, so the loader never edits one; the board check in step 2 is what keeps a payload off the wrong machine.

The payload header and handoff struct are defined in `malum/malum-xlate/malum_handoff.h`, which the loader and stub both include.

XNU starts the other CPUs with PSCI calls to the stub. The stub gives each CPU an ID that XNU can tell apart, starts it through the firmware at EL2, sets up its virtual GIC interface and enters XNU's reset code at EL1 ([KERNEL.md](KERNEL.md)).

## Differences from the Pi 5 path

| | Pi 5 | Altra |
|---|---|---|
| Loader | Pi firmware loads `kernel_2712.img` (Linux `Image` header) | UEFI app |
| Addresses | `#define`s in `malum_el2.c` / `malum_pack.py` | Set in `pack_altra.py` from the M1 inventory, checked against ACPI by the loader |
| GIC | GIC-400 (v2), shimmed | GICv3; EL2 passes interrupts to XNU through the virtual GIC interface |
| Timer | 54 MHz | `CNTFRQ_EL0` |
| Console | RP1 UART0 / J14 | SPCR UART → BMC SOL |
| Framebuffer | VideoCore mailbox | GOP (ASPEED VGA) |
| Kexts | `ravyn_pi5=1` | Omitted; Pi kexts stay inert |
