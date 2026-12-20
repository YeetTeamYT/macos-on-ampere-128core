<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# GPUs for macOS on the Astra

macOS on the Astra drives AMD Polaris cards (GCN 4, gfx8, display engine DCE 11.2) through pectin: `pectin-amdgpu` posts the card and starts it, the kext's `PectinPolarisAccelerator` owns its ring, radeonsi draws WindowServer's frames, and `PectinPolaris.bundle` gives apps a Metal compute device. Nothing else (Vega, RDNA, NVIDIA, Intel) has a driver here.

## Status

| Status | Meaning |
|---|---|
| **Tested on the Astra** | Booted macOS on the Astra with the card and passed the README's GPU checks; the bring-up log has the run |
| **Tested on the Pi 5** | Ran with pectin under macOS on a Raspberry Pi 5 (pectin's fork), not yet on the Astra |
| **Should work** | Same chip as a tested card: pectin accepts its PCI ID and picks firmware, golden registers and shader engines from it. Untested |
| **Not supported** | pectin refuses the PCI ID |

| Card | Chip | PCI ID (revision) | Status | Evidence |
|---|---|---|---|---|
| XFX RX 460 4 GB | Polaris 11 | `1002:67ef` (`cf`) | **Tested on the Astra** | M13, boots 1–58; `m13-polany1-20261219-193330`: radeonsi checks, GPU direct HDMI at 57 fps |
| RX 580 8 GB | Polaris 20 | `1002:67df` | **Tested on the Pi 5** | pectin fork, 2026-12-18 to 20: gfx-init, Metal compute, llama.cpp runs, WindowServer compositing and scanout on the card |

## Should work

Every PCI ID that Linux's amdgpu lists as Polaris 10 or 11 (`pciidlist` and `asic_type_quirks` in `drivers/gpu/drm/amd/amdgpu/amdgpu_drv.c`). Names are libdrm's `data/amdgpu.ids`; a device ID covers several cards, told apart by revision.

| Chip | Shader engines × CUs | Cards | Device IDs |
|---|---|---|---|
| Polaris 10, 20, 30 | 4 × 9 (RX 470/570: 32 CUs on) | RX 470, 480, 570, 580, 590, 590 GME, 580 2048SP, Pro 580X, Radeon Pro WX 5100 / WX 7100, Pro V7300X / V7350x2, Embedded E9390 / E9550 / E9560 | `67c0` `67c1` `67c2` `67c4` `67c7` `67c8` `67c9` `67ca` `67cc` `67cf` `67d0` `67d4` `67df` `6fdf`, and `67ff` at revisions `e3` `e7` `f3` `f7` |
| Polaris 11, 21 | 2 × 8 (RX 460: 14 CUs on) | RX 460, 560, 560X, Radeon 550 (`67ef:ef`), Pro 465, Radeon Pro WX 4100, Pro V5300X, Embedded E9260 | `67e0` `67e1` `67e3` `67e7` `67e8` `67e9` `67eb` `67ef`, and `67ff` at other revisions |

What could still differ from the RX 460, by card:

- **VRAM window.** The kext needs the VRAM BAR that macOS sees to equal Linux's. The Astra's firmware gives the RX 460 a 4 GiB BAR; whether an 8 GB card gets 8 GiB is [HARDWARE.md](HARDWARE.md) question 10.
- **Memory clock.** `astra-polaris start` holds memory at its top level, which HDMI needs while the GPU copies. On the Pi the RX 580 once dropped off the bus with memory held high (pectin, 2026-12-18); watch for that first.
- **Outputs.** pectin drives HDMI and DVI (single-link TMDS), read from the card's own VBIOS. DisplayPort needs link training and does not work yet, so a card needs an HDMI or DVI port.
- **2 GB cards.** radeonsi takes 1 GiB of VRAM per process (`AC_PECTIN_HEAP_MB`), so two renderers fill one.
- **Firmware.** Some RX 470/480/570/580 and RX 560 revisions run a different SMC image (`k_smc`, `k2_smc`), picked by revision as amdgpu does; only the RX 460's image has run here.

## Not supported

| Chip | Cards | Device IDs | Why |
|---|---|---|---|
| Polaris 12 | RX 540, 550 (`699f:c7`), 540X, 550X, RX 640, Pro WX 2100 / 3100 / 3200, E9170 / E9171 | `6980`–`699f` | Its own firmware and golden registers, which pectin lacks |
| Vega M | Intel Kaby Lake-G's Radeon RX Vega M | `694c` `694e` `694f` | Not a PCIe card |
| Others | Tonga, Fiji, Vega, RDNA and later; other vendors | | No driver |

## After a swap

See the README's steps under "The RX 460": `astra-machine`, `astra-polaris record`, `build`, `astra-pack`. When a card passes, add it to the tested table with its run name.
