# Bring-up log

Newest first. One row per hardware run.

| Date | Run | Commit (repo / Malum) | Milestone | Result | Next |
|---|---|---|---|---|---|
| 2026-12-16 | `m4-shell2-20261216-205942` | f145bc9 | M4 | **Pass**, same payload: shell again, `hw.memsize: 7444889600`, root on `disk1s1`. Learned: typed lines are cut at 32 characters, the size of the UART's receive FIFO. Unattended recovery to Linux | Type in small chunks |
| 2026-12-16 | `m4-ramdisk1-20261216-205332` | f8542e5 | M4 | **Pass: root shell** (`localhost:/ root#`) 33 s after entry, from the restore ramdisk. `uname -a` prints `Darwin Kernel Version 27.2.0 ... RELEASE_ARM64_VMAPPLE arm64`, `hw.ncpu: 1`. Learned: the EL1 shim runs Apple's arm64e programs unchanged on Neoverse N1, and console input works. Unattended recovery to Linux | Repeat it |
| 2026-12-16 | `m3-root-wait2-20261216-204122` | 28bd0f2 | M3 | **Pass**, same payload: same root device wait, 30 s after entry, no panic, unattended recovery to Linux. Learned: the result repeats. 5 of 25 debugging boots used | M4; more CPUs moved to M6 |
| 2026-12-16 | `m3-platform1-20261216-203247` | 28bd0f2 | M3 | **Pass: XNU waits for a root device** (`Waiting on <dict ... IOMedia ... Apple_HFS`) 30 s after entry with `cpus=1`; no panic. Learned: the fixed-address devices were the last blocker, and timers run. Capture ended at the timeout, power cycle, Linux back | Repeat it |
| 2026-12-16 | `m3-vgic1-20261216-202610` | c8e4b1a | M3 | **First XNU console output** (`Darwin Kernel Version 27.2.0`). Learned: Group 0 GIC access was the hang. Panics on an SError (`esr=0xbe000411`) when `AppleVirtualPlatform` reads a hypervisor device at `0x30010000`. Power cycle, Linux back | Make its three fixed-address mappings fail cleanly |
| 2026-12-16 | `m3-watch4-20261216-201355` | 65f29c2 | M3 | Hung. Learned: with the UART patch XNU gets through `serial_init`; output stops while it maps the GIC, just before it writes Group 0 registers (`ICC_BPR0_EL1`, `ICC_IGRPEN0_EL1`), which firmware at EL3 may own here. The sampler depends on the GIC too, so it can't prove the CPU stalled. Power cycle, Linux back | Give XNU the virtual GIC interface from EL2 |
| 2026-12-16 | `m3-sbsa-uart1-20261216-200458` | 1b3a3a5 | M3 | Hung, still silent after the same `hvc`. Learned: XNU's PL011 setup is not the only problem. Power cycle, Linux back | Sample every 2 µs, and reset from EL2 to tell a dead UART from a stalled CPU |
| 2026-12-16 | `m3-watch3-20261216-195134` | 0aa675a | M3 | Hung (3rd in a row): 100 µs samples follow XNU through early startup, then all output stops during a DeviceTree lookup, shortly before `serial_init`. Power cycle, Linux back | Skip XNU's PL011 setup; needs the owner's OK to boot again |
| 2026-12-16 | `m3-watch2-20261216-194402` | 8f717d6 | M3 | Hung (2nd in a row): EL2 timer test passed, still no 5 s samples. Power cycle, Linux back | Sample every 100 µs |
| 2026-12-16 | `m3-watch1-20261216-193302` | 8df1361 | M3 | Hung: same last line as `m2-stub1`, no 5 s samples from the EL2 sampler. Power cycle, Linux back | Test the sampler's timer |
| 2026-12-16 | `m2-inventory-20261216-182313` | 1744b08 / f10c1ef | M2 | Pass: without a payload the loader still prints the M1 inventory. Same ACPI, CPU and GOP values; only loader-related memory map entries moved. Unattended recovery to Linux | M3 |
| 2026-12-16 | `m2-stub1-20261216-181316` | 83a39e7 / 5b78f5c | M2 | Pass: loader entered the EL2 stub, banner and registers on the console, stub entered XNU. XNU turned its MMU on and made one `hvc` (`0x8300ff01`, hypervisor UUID query), then silence until the 7 min capture ended. Power cycle, unattended recovery to Linux | M3: find where XNU stops and get its console output |
| 2026-12-16 | `m1-inventory1-20261216-174226` | M1 PR / e7290ca | M1 | Pass: `MalumAmpere.efi` ran at EL2 via `BootNext`, full inventory captured, unattended recovery to Linux | M2 |
| 2026-12-16 | `netplan-usb-nic-20261216-173400` | d2acc41 / e7290ca | M0 | Clean reboot after adding the USB Ethernet adapter to netplan: same IP, `login:` in 2 min 43 s, no failed units | M1 |
| 2026-12-16 | `netplan-optional-20261216-172520` | 68a29d9 / e7290ca | M0 | Clean reboot after marking unused ports optional: `login:` 2 min 43 s after the reboot command, no failed units | M1 |
| 2026-12-16 | `m0-run3-20261216-171900` | 68a29d9 / e7290ca | M0 | Pass: power cycle, firmware to `login:` captured, Linux back over SSH | Remove the 2 min network wait |
| 2026-12-16 | `m0-run2-20261216-171352` | 68a29d9 / e7290ca | M0 | Pass: same as run 3 | Run 3 |
| 2026-12-16 | `m0-run1-20261216-170843` | 68a29d9 / e7290ca | M0 | Pass: same as run 3 | Run 2 |
| 2026-12-16 | `user-reboot-20261216-165635` | pre-68a29d9 working tree / e7290ca | M0 | Manual reboot after apt upgrade: first full capture; kernel 7.0.0-48, `console=ttyAMA0,115200` active | M0 runs |
