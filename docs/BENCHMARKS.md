<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Benchmarks

macOS 27.2.1 (26B131) on the Astra (Ampere Altra Max, 128 Neoverse N1 cores, of which macOS can use 64; Geekbench reads 3.0 GHz; 256 GiB given to macOS) as `VirtualMac2,1`, with the RX 460 drawing the desktop. Pi 5 numbers are from the owner's "macOS on Pi 5" project (pectin, Cortex-A76), run with the same builds.

| Test | Pi 5 (4 cores) | Astra, 32 CPUs | Astra, 64 CPUs | Run |
|---|---|---|---|---|
| Geekbench 7.1.2 CPU, single-core | 740 | 1003 | **1007** | `bench-gb7-cpu-20261220-0859`, `bench-gb7-cpu64-20261220-1246` |
| Geekbench 7.1.2 CPU, multi-core | 1883 | 17112 | **23492** | `bench-gb7-cpu-20261220-0859`, `bench-gb7-cpu64-20261220-1246` |
| Cinebench 2026, multi-thread | 589 | not run | **11298** | `bench-cb-cpux64-noam-20261220-1124` |
| Cinebench 2026, single-thread | 165 | not run | **206** | `bench-cb-cpu1-64-20261220-1140` |
| Geekbench 7.1.2 Metal | 219 (V3D) | crashed (RX 460) | not run | `bench-gb7-gpu-rx460-20261220-0906` |

Logs are in `logs/` on the harness machine (not committed). JetKVM screenshots of each run (before, during, after) are not committed.

## Notes

- **Cinebench multi-thread scales with cores.** At 64 CPUs one pass of the scene takes 106 s; at 32 it took 199 s, 1.87 times as long. A 32-CPU score wasn't kept: we stopped that run to spend the time on 64.
- **Cinebench single-thread is one pass of the same scene on one core:** 1844 s (30.7 min) here, for 205.85. That's 1.25 times the Pi 5's 165, close to the ratio of their clocks (3.0 GHz against the Pi's stock 2.4).
- **A window drawing during a run costs a little.** With Activity Monitor's CPU History open (64 graphs updating), Cinebench scored 11163 (`bench-cb-cpux64-20261220-1106`), with passes of 107–108 s. With it closed: 11298, passes of 106 s. The table uses the run with nothing open.
- **Geekbench uploads give no public link.** The upload succeeds, but every result comes back as ID 0 (`https://browser.geekbench.com/v7/cpu/0`, claim key 0). The Pi 5 gets the same answer, with "Pre-Release Hardware Blocked": Geekbench Browser rejects the `VirtualMac2,1` model. The scores come from the logs.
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

Run Cinebench from its read-only disk image, and detach and attach the image again before each run. The EL1 shim turns pointer-authentication instructions into NOPs in the page cache ([KERNEL.md](KERNEL.md)), so after one run the cached `crashhandler.module.xlib` no longer matches its signature. Cinebench checks this at start-up and stops with "The following libraries seem to be broken. Please make sure the Digicert root certificate is installed". A copy of the app on the data volume fails the same way.
