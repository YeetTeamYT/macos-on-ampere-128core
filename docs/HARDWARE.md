# Thelio Astra hardware notes

Fill in from measurements (M0) and the EFI inventory (M1). Mark each value with its source.

## Known

| Item | Value | Source |
|---|---|---|
| CPU | Ampere Altra Max, 128× Neoverse N1 (ARMv8.2, no PAuth) | Ampere |
| Page sizes | 4K / 16K / 64K granules supported | Ampere docs |
| RAM | 512 GB: 8× 64 GB DDR4-3200 RDIMM | Owner |
| BMC | OpenBMC at `astra-bmc.mmoffice.net` | Owner |
| BMC identity | ASRock Rack (manufacturer 49622), product 8257, firmware revision 1.06 | `ipmitool mc info` |
| BMC host console | `ssh -p 2200` with a password (via sshpass); shows firmware checkpoints, UEFI prompts and Linux systemd output | Owner |
| BMC console account | Must be created as Administrator | Owner |
| Board, UEFI | ALTRAD8UD2-1L2Q, BIOS 2.01.SYS01 (11/22/2024) | Linux kernel log (DMI) |
| UEFI mode | "MFG mode" | Owner |
| Display | UEFI draws to the BMC's VGA (KVM); Linux switches to the RTX 4080 | Owner |
| Secure Boot | Disabled | Owner, `mokutil --sb-state` |
| Linux | Ubuntu 26.04 on the Kingston NVMe, LVM root | Owner, `lsblk` |
| Linux NVMe (never write) | KINGSTON SKC3000S1024G, serial `50026B7686D50F6C` | `lsblk` |
| macOS NVMe | KXG60ZNV1T02 TOSHIBA, serial `51IF300SFQH1`, empty | Owner, `lsblk` |
| UEFI boot entries | `Boot0000` Ubuntu, `Boot0003` built-in EFI Shell | `efibootmgr` |

NVMe device names (`nvme0n1`, `nvme1n1`) are not stable identifiers; use serials.

## Phase 0 (M0)

- [x] BMC firmware: OpenBMC, firmware revision 1.06.
- [x] Host console: `ssh -p 2200`; shows UEFI output, not just Linux.
- [x] Console baud: 115200 (ACPI SPCR, from the Linux kernel log).
- [ ] BMC SSH key login supported?
- [x] Power control: IPMI over LAN works at OPERATOR privilege. Redfish untested.
- [ ] UEFI boot entry ID to use for `BootNext`: assigned when `MalumAmpere.efi` gets an entry (M1). `Boot0003` is the EFI Shell.
- [x] Second NVMe for macOS: Toshiba, serial `51IF300SFQH1`.

## M1 inventory

| Item | Value |
|---|---|
| Firmware entry EL | |
| `MIDR_EL1` | |
| `ID_AA64MMFR0_EL1` (TGran16) | |
| `CNTFRQ_EL0` | |
| MPIDR layout | |
| GICD / GICR / ITS bases | |
| SPCR UART base, type | `0x100002600000`, PL011, mmio32 (Linux kernel log) |
| ECAM segments (MCFG) | |
| GOP mode, framebuffer base, stride | |
| Largest contiguous DRAM range | |

## Open questions

1. Does the vma2 kernelcache include a generic NVMe driver?
2. Can `AppleVirtualPlatformPCIEMSIController` work without a GICv2m MSI frame (Altra has ITS)?
3. XNU arm64 CPU-count ceiling in 26B131.
4. Is the GIC-400 WFI relay in Malum's EL2 stub needed on GICv3?
5. Does an unsigned EFI app boot? Secure Boot is disabled, so it should; untested.
