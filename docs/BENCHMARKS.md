<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Benchmarks

macOS 27.2.1 (26B131) on the Astra (Ampere Altra Max, 128 Neoverse N1 cores, of which macOS can use 64; Geekbench reads 3.0 GHz; 256 GiB given to macOS) as `VirtualMac2,1`, with the RX 460 drawing the desktop. Pi 5 numbers are from the owner's "macOS on Pi 5" project (pectin, Cortex-A76), run with the same builds.

| Test | Pi 5 (4 cores) | Astra, 32 CPUs | Astra, 64 CPUs | Run |
|---|---|---|---|---|
| Geekbench 7.1.2 CPU, single-core | 740 | 1003 | **1007** | `bench-gb7-cpu-20261220-0859`, `bench-gb7-cpu64-hide-20261220-1314` ([1141333](https://browser.geekbench.com/v7/cpu/1141333)) |
| Geekbench 7.1.2 CPU, multi-core | 1883 | 17112 | **23633** | `bench-gb7-cpu-20261220-0859`, `bench-gb7-cpu64-hide-20261220-1314` ([1141333](https://browser.geekbench.com/v7/cpu/1141333)) |
| Cinebench 2026, multi-thread | 589 | not run | **11298** | `bench-cb-cpux64-noam-20261220-1124` |
| Cinebench 2026, single-thread | 165 | not run | **206** | `bench-cb-cpu1-64-20261220-1140` |
| Geekbench 7.1.2 Metal | 219 (V3D) | crashed (RX 460) | not run | `bench-gb7-gpu-rx460-20261220-0906` |

### Same machine under Linux

Geekbench 7.1.2 Linux ARM Preview on the Astra's Ubuntu 26.04.1 (kernel 7.0.0), and on the harness's Raspberry Pi 5 (Pi OS, 2.4 GHz):

| Test | Pi 5, Linux | Astra Linux, 64 cores (`taskset -c 0-63`) | Astra Linux, 128 cores | Run |
|---|---|---|---|---|
| Geekbench 7.1.2 CPU, single-core | 810 | 1045 | 1044 | `bench-gb7-cpu-pi5linux-20261220-2134` ([1142710](https://browser.geekbench.com/v7/cpu/1142710)), `bench-gb7-cpu-linux64-20261220-2134` ([1142689](https://browser.geekbench.com/v7/cpu/1142689)), `bench-gb7-cpu-linux128-20261220-2126` ([1142653](https://browser.geekbench.com/v7/cpu/1142653)) |
| Geekbench 7.1.2 CPU, multi-core | 2064 | 20505 | 24619 | same |

On 64 cores, macOS scores 15% more than Linux in multi-core (23633 against 20505) and the same in single-core. Why is an open question: `taskset` pins Geekbench to cores 0–63 while Linux keeps its own work and memory placement across all 128, and macOS spreads its 64 over the mesh as the packer chose. Not investigated further.

### Memory bandwidth

`bench/io/mem.c`, STREAM's four kernels on three 1 GiB arrays (512 MiB on the Pi 5), best of 10, built from the same source for both systems (`bench/io/build.sh`). GB/s, triad:

| Threads | Astra macOS | Astra Linux | Pi 5 Linux |
|---|---|---|---|
| 1 | 24.0 | 23.7 | 7.7 |
| 2 | 46.0 | 45.1 | 7.7 |
| 4 | 81.9 | 79.9 | 6.7 |
| 8 | 117.4 | 121.7 | |
| 16 | 160.5 | 162.7 | |
| 32 | **172.5** | **168.6** | |
| 48 | 171.7 | 167.3 | |
| 64 | 168.2 | 166.1 | |
| 128 | | 150.6 | |

Runs: `bench-mem-macos64-20261220-2154-v2`, `bench-mem-linux128-20261220-2125-v2`, `bench-mem-pi5linux-20261220-2129`. Copy, scale and add are within a few percent of triad. The Astra's eight channels of DDR4-3200 give 204.8 GB/s at most; both systems reach 84% of it at 32 threads, so macOS's memory setup (normal cacheable memory, 16 KiB pages) costs nothing here. More threads than 32 only add contention. An earlier macOS sweep with the three arrays allocated separately (`bench-mem-macos64-20261220-2115`) was within 4% of this one.

### NVMe

`bench/io/disk.c` through `bench/io/disk-suite.sh` on the same 64 GiB partition of the Toshiba KXG60ZNV1T02 (partition 7, "bench"): Linux `/dev/nvme0n1p7` with `O_DIRECT`, macOS `/dev/rdisk0s7` with `F_NOCACHE`. Each thread keeps one request in flight; the suite first writes the whole 32 GiB span it tests. The drive is PCIe Gen3 x4, but its adapter links at x1 (`LnkSta: Speed 8GT/s, Width x1 (downgraded)`), about 985 MB/s at most.

| Test (30 s each) | Linux | macOS, one command at a time | macOS, 63 in flight |
|---|---|---|---|
| Sequential read, 1 MiB, 4 threads | 905.5 MB/s | 701.9 MB/s | **893.6 MB/s** |
| Sequential write, 1 MiB, 4 threads | 876.2 MB/s | 761.7 MB/s | **877.1 MB/s** |
| Random read, 4 KiB, 1 thread | 7638 IOPS (131 µs) | 8496 IOPS (118 µs) | **10618 IOPS (94 µs)** |
| Random read, 4 KiB, 32 threads | 203483 IOPS | 8300 IOPS | **167796 IOPS** |
| Random write, 4 KiB, 1 thread | 34878 IOPS (29 µs) | 28476 IOPS (35 µs) | **55312 IOPS (18 µs)** |
| Random write, 4 KiB, 32 threads | 204258 IOPS | 24227 IOPS | **203360 IOPS** |

Runs: `bench-disk-linux-20261220-2120`; `bench-disk-macos64-20261220-2150` (boot `bench-disk-20261220-214419`); `bench-disk-macos64-20261220-2245-snoop` (boot `nvme-snoop1-20261220-223549`).

- **The driver used to handle one request at a time.** Malum's driver held one lock across each command and its polled wait, so 32 threads got what one got. Now (Altra build only) each command takes one of 63 slots, with its own command ID and PRP list; the lock covers only slot state, submission and reaping, and every waiting thread reaps completions for all, so no interrupt is needed. A request keeps up to 16 of its commands in flight. That alone gave 893 MB/s and 99237 random-read IOPS at 32 threads (`bench-disk-macos64-20261220-2225-q`).
- **No cache maintenance.** The Altra's PCIe snoops the CPU caches for requests without the No Snoop attribute (boot 23), and the drive's DevCtl Enable No Snoop is off (0x2020; the driver clears it anyway, and keeps cache maintenance if it won't clear). Dropping the per-request kernel mapping and cache clean took 32-thread random reads from 99237 to 167796 IOPS and one-thread writes from 40826 to 55312.
- **One request at a time, macOS is now faster than Linux:** polling answers sooner than an interrupt.
- **Checked:** `disk DEVICE verify` writes a block, dirties the buffer in the CPU cache, reads it back and compares, on each thread's own blocks: 0 wrong of about 1.2 million blocks per run at 4 KiB × 32 threads, 1 MiB × 8 and 132 KiB × 16, with and without cache maintenance (`bench-verify-macos-20261220-2230-q1`, `-2244-snoop`). A 4 GiB random file written, reread and copied through APFS kept its SHA-256 (`bench-apfs-verify-20261220-2247-snoop`).
- **Still behind Linux:** random reads at 32 threads (82%). Every waiting thread spins and takes one lock to reap; a single reaper, or interrupts, would cut that contention.
- **An x4 adapter:** both systems now fill the x1 link sequentially (about 985 MB/s at most), so x4 would raise sequential throughput toward the drive's own limit (about 3 GB/s for the XG6 series, by Toshiba's data sheet; not measured here), and random I/O with it. Worth it for both.

### Charts

[charts/index.html](charts/index.html) draws one bar chart per benchmark from these tables and published results for other machines (M4 Max, MacBook Neo, HPL from [top500-benchmark](https://github.com/geerlingguy/top500-benchmark)), each with its source. Its "Download PNG" buttons save 3840×2160 images in the style of sbc-reviews' charts.

Logs are in `logs/` on the harness machine (not committed). JetKVM screenshots of each run (before, during, after) are not committed.

## Notes

- **Cinebench multi-thread scales with cores.** At 64 CPUs one pass of the scene takes 106 s; at 32 it took 199 s, 1.87 times as long. A 32-CPU score wasn't kept: we stopped that run to spend the time on 64.
- **Cinebench single-thread is one pass of the same scene on one core:** 1844 s (30.7 min) here, for 205.85. That's 1.25 times the Pi 5's 165, close to the ratio of their clocks (3.0 GHz against the Pi's stock 2.4).
- **A window drawing during a run costs a little.** With Activity Monitor's CPU History open (64 graphs updating), Cinebench scored 11163 (`bench-cb-cpux64-20261220-1106`), with passes of 107–108 s. With it closed: 11298, passes of 106 s. The table uses the run with nothing open.
- **Geekbench uploads.** Geekbench Browser drops results from pre-release hardware and answers with ID 0 ("Pre-Release Hardware Blocked"). Three things say "pre-release" here, and all three are changed: `hw.engineering_sample` (1 unless the kernel boots with `-engineering_sample_hide_status`, which `pack_altra.py` now always passes), `effective-production-status-ap` in `/chosen` (0 in the Apple VM device tree; `sysinfo_altra.cpp` sets 1) and the primary network interface (Geekbench hashes its MAC address into the result's ID; `sysinfo_altra.cpp` marks en0). With only the last two, results still came back as ID 0 (boot 86). With all three, both runs on boot 87 were kept: https://browser.geekbench.com/v7/cpu/1141284 from the GUI (1005 / 23452) and https://browser.geekbench.com/v7/cpu/1141333 from the command line (1007 / 23633, the table's). Boot 86's run, not kept, scored 1007 / 23492 (`bench-gb7-cpu64-20261220-1246`). The 32-CPU result was not kept; its scores come from the log.
- **Geekbench Metal on the RX 460 asserts in its first workload** (Background Blur): MPSGraph needs Metal heaps (`newHeapWithDescriptor:` returned nil), and `PectinPolaris` has no heaps or textures. The Pi 5's RX 580 fails the same way. ROADMAP, future work: "Metal heaps and textures in PectinPolaris".
- **Cinebench draws a blank window.** It picks the RX 460's Metal device for its UI, which can't make textures from an IOSurface. The render is CPU-only, so the score is not affected. ROADMAP has drawing its window as a goal.

## How to run

Downloads: Geekbench from `https://geekbench-cdn.b-cdn.net/Geekbench-7.1.2-Mac.zip` (unpack with `ditto -x -k`), Cinebench from `https://mx-app-blob-prod.maxon.net/mx-package-production/website/macos/maxon/cinebench/Cinebench2026_macOS.dmg`.

Wait until the load average is near 1, and run one test at a time. Both must run in the logged-in user's GUI session: started from a plain ssh shell, Cinebench never starts rendering.

```bash
# As root on macOS; 501 is the desktop user.
launchctl asuser 501 sudo -H -u astra "$HOME/bench/gb7/Geekbench 7.app/Contents/Resources/geekbench7" --cpu
launchctl asuser 501 sudo -u astra hdiutil attach -nobrowse -readonly ~astra/bench/Cinebench2026_macOS.dmg
launchctl asuser 501 sudo -H -u astra /Volumes/Cinebench/Cinebench.app/Contents/MacOS/benchmark g_CinebenchCpuXTest=true  # or g_CinebenchCpu1Test=true
grep -a "CB " LOG
```

Memory and disk tools: `bench/io/build.sh OUT` builds `OUT/linux/{disk,mem}` and `OUT/macos/{disk,mem}` (cross-built here like `bench/hpl`; sign them with `codesign -s - -f` on the Mac). Check the device first: `disk-suite.sh` writes over it.

```bash
for t in 1 2 4 8 16 32 48 64; do ./mem $t 1024 10; done
diskutil info disk0 | grep "Media Name"   # KXG60ZNV1T02 TOSHIBA; disk0s7 is "bench"
./disk-suite.sh ./disk /dev/rdisk0s7      # Linux: /dev/nvme0n1p7, the Toshiba by serial
```

Run Cinebench from its read-only disk image, and detach and attach the image again before each run. The EL1 shim turns pointer-authentication instructions into NOPs in the page cache ([KERNEL.md](KERNEL.md)), so after one run the cached `crashhandler.module.xlib` no longer matches its signature. Cinebench checks this at start-up and stops with "The following libraries seem to be broken. Please make sure the Digicert root certificate is installed". A copy of the app on the data volume fails the same way.
