# Boot flow

```
UEFI firmware
  └─ BootNext → EFI/malum/MalumAmpere.efi        (this repo, loader/)
       1. read ACPI: MADT, SPCR, MCFG, GTDT; GOP; memory map; CNTFRQ_EL0
       2. load payload: EL2 stub, kernelcache, TrustCache, DT template (from Malum's packer)
       3. patch Apple DT + boot_args with the board's values
       4. allocate fixed regions, ExitBootServices()
       5. jump to EL2 stub at EL2, x0 = handoff struct
  └─ Malum EL2 stub (TARGET_ALTRA)                (ProjectMalum, malum-xlate/malum_el2.c)
       HCR_EL2.VM=0, PSCI CPU_ON for secondaries, drop to EL1
  └─ XNU vma2 (translated arm64e → v8.2)          (ProjectMalum, malum-xlate/)
```

## Handoff struct (draft)

Passed in `x0` from the loader to the EL2 stub. Versioned so the stub can reject a mismatch.

| Field | Meaning |
|---|---|
| `magic`, `version` | `'MALA'`, 1 |
| `uart_pa`, `uart_type` | From SPCR |
| `gicd_pa`, `gicr_pa`, `gicr_stride` | From MADT |
| `cpu_count`, `mpidr[]` | From MADT, capped by `cpus=` |
| `kernel_entry_pa`, `boot_args_pa` | Allocated by the loader |
| `cntfrq` | `CNTFRQ_EL0` |

## Differences from the Pi 5 path

| | Pi 5 | Altra |
|---|---|---|
| Loader | Pi firmware loads `kernel_2712.img` (Linux `Image` header) | UEFI app |
| Addresses | `#define`s in `malum_el2.c` / `malum_pack.py` | From ACPI via handoff struct |
| GIC | GIC-400 (v2), shimmed | GICv3, stock vma2 path |
| Timer | 54 MHz | `CNTFRQ_EL0` |
| Console | RP1 UART0 / J14 | SPCR UART → BMC SOL |
| Framebuffer | VideoCore mailbox | GOP (ASPEED VGA) |
| Kexts | `ravyn_pi5=1` | Omitted; Pi kexts stay inert |
