# Thelio Astra hardware notes

Fill in from measurements (M0) and the EFI inventory (M1). Mark each value with its source.

## Known

| Item | Value | Source |
|---|---|---|
| CPU | Ampere Altra Max, 128× Neoverse N1 (ARMv8.2, no PAuth) | Ampere |
| Page sizes | 4K / 16K / 64K granules supported | Ampere docs |
| BMC host console | Web UI SOL page | System76 Astra setup docs |

## Phase 0 (M0)

- [ ] BMC firmware (OpenBMC or other) and version.
- [ ] Host console: `ssh -p 2200` or `ipmitool sol activate`? Does it show UEFI output, not just Linux?
- [ ] Console baud.
- [ ] BMC SSH key login supported?
- [ ] Power control: IPMI over LAN and/or Redfish?
- [ ] UEFI boot entry ID to use for `BootNext`.
- [ ] Second NVMe installed for macOS: model, serial.

## M1 inventory

| Item | Value |
|---|---|
| Firmware entry EL | |
| `MIDR_EL1` | |
| `ID_AA64MMFR0_EL1` (TGran16) | |
| `CNTFRQ_EL0` | |
| MPIDR layout | |
| GICD / GICR / ITS bases | |
| SPCR UART base, type | |
| ECAM segments (MCFG) | |
| GOP mode, framebuffer base, stride | |
| Largest contiguous DRAM range | |

## Open questions

1. Does the vma2 kernelcache include a generic NVMe driver?
2. Can `AppleVirtualPlatformPCIEMSIController` work without a GICv2m MSI frame (Altra has ITS)?
3. XNU arm64 CPU-count ceiling in 26B131.
4. Is the GIC-400 WFI relay in Malum's EL2 stub needed on GICv3?
5. Does UEFI enforce Secure Boot for unsigned EFI apps?
