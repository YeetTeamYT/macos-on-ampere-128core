# Rosetta 2 on the Altra

x86_64 programs run, with correct clocks and timers (`shared-2`), and so does an x86_64 app with a window (`rosetta-si18`). Two things were in the way: 40-bit addresses with 4 KB pages, and Rosetta's assumption of a 24 MHz system counter; the Altra's runs at 25 MHz.

Tested so far:

- **Command line programs:** 10 minutes of `sort`, `perl`, `gzip`, `bzip2`, `openssl`, `awk` and process starts, five loads at once: 399 passes, every result equal to arm64's (`rosetta-si18`).
- **One app with a window:** KeePassXC 2.8.0, which has only x86_64 code. It ran translated, drew its window, took clicks and typing, and quit. It was started once.
- **Not tested:** TextEdit, because macOS 27.2.1 has no x86_64 code in it; a run longer than 10 minutes; an app that needs Metal, since our Metal plug-ins have no x86_64 code. macOS started its own Installer app as arm64e although x86_64 was asked for, so that says nothing about Rosetta.

## What was wrong: 40-bit addresses with 4 KB pages

x86_64 processes use 4 KB pages, and XNU keeps a separate `TCR_EL1` value for them. `pack_altra.py` raised the physical address limit from 40 to 48 bits only in the values for 16 KB pages. The first CPU to switch to an x86_64 process could then reach no RAM, not even its exception vectors, and faulted on the same instruction forever (`sync3-5`):

```
PC / ELR_EL1 / FAR_EL1  0xfffffe0009ec8200   the kernel's synchronous exception vector
ESR_EL1                 0x86000000           address size fault on an instruction fetch
LR                      0xfffffe000a08ad04   pmap_switch_user_ttb, just after it writes TCR_EL1
TCR_EL1                 0x3265112511         4 KB pages, 40 bits; the other CPUs have 0x356511a511
```

Two samples 51 seconds apart were the same. This comes before a thread is bound to its CPU, so `malum_rosetta_cpu=63` made no difference (`sync3-4`). With the third value patched too ([KERNEL.md](KERNEL.md#physical-address-size-needs-a-patch)), no CPU stops (`sync3-6`). The hangs in `sync2-1`..`3` looked the same from outside, but weren't sampled.

## What was wrong next: the 25 MHz counter

Every x86_64 command exited within about a second with code 134 (`sync3-6`):

```
assertion failed [__builtin_arm_rsr64("CNTFRQ_EL0") == kFreq24mhz]: Unsupported counter frequency, check value of CNTFRQ_EL0
(ThreadContext.cpp:361 init)
```

Malum runs the Pi 5's counter at 24 MHz with its own firmware file. On the Altra, firmware sets `CNTFRQ_EL0`, only the highest exception level can write it, and we don't flash firmware.

Rosetta (26B131) has the 24 MHz in 71 places:

| File | Places | What the code does |
|---|---|---|
| `/usr/libexec/rosetta/runtime` | `0x5880` | Compares `CNTFRQ_EL0` with 24000000 (`mov` and `movk` into `w9`) and asserts |
| the same | `0x21364` | Turns counter ticks into nanoseconds: times 125 (`mov x23, #0x7d`), divided by 3 |
| `/usr/libexec/rosetta/oahd-helper` | `0xde5c` | The same conversion |
| `aot_shared_cache.0` to `.6` in `/System/Cryptexes/Rosetta/System/Library/dyld` | 68, about every 128 MB | The same conversion, for the system libraries Apple translated in advance |

At 25 MHz a tick is 40 ns, which is 120/3. With only the runtime changed, programs ran but `mach_absolute_time` was 25/24 fast (`shared-1`: 57.6 s passed while it counted 60), because libSystem's copy is in the shared cache. A program's own `rdtsc` was right.

The files are on read-only, signed volumes, so `--rosetta-timebase` changes them in memory (`rosetta_timebase.h`):

- **Where:** at the exit of the kernel's `cs_validate_page`, after a page's hash has been checked and before a program can use it. Pages that macOS drops and reads again pass through there again.
- **Match:** the page's file offset must be one of the 71, and the instructions there must be the expected ones: five words for a conversion, four for the check. The hook doesn't know the file's name. Run on every file on the disk from 15 KB up (113,919 paths), the match found only Rosetta's own files (`shared-2`, `-rosetta/match-all.txt`).
- **Write:** only if the kernel's mapping of the page is writable. Each change prints a `[BREADCRUMB]` line with `id=0x...2500`, the file offset and the frequency.
- **Cost:** 48 ns for each 16 KB page that is checked, measured in a macOS program. At 24 MHz nothing is changed.

A macOS update moves the offsets. If the runtime's change is missing, programs stop with the assertion above; if only the shared cache's are, clocks run 4.2% fast. `clocks-x86_64 60` against another machine's clock shows that.

In `rosetta-si18` the x86_64 clock was compared four times, 60 seconds each, with the Raspberry Pi's clock: +0.077%, +0.084% and +0.062% under load, +0.033% without. These are upper limits, not a measured drift: the outside time (60.02 to 60.05 s) includes starting the program and the ssh connection's delays, so it is always a little long. The test allows 0.3% under load and 0.1% without, enough to find the 4.2% error, but not to judge the clock more finely.

## Turning Rosetta on and off

Rosetta stays off by default, by the owner's choice: its four files wait in `/var/root/rosetta-off`, and `astra-pack` keeps the EL2 gate closed. To use it, boot a payload packed with `MALUM_EL2_ROSETTA_AIDR=1`, then run on macOS, as root:

```bash
scp malum/altra-setup/rosetta.sh root@astra-macos:/var/root/   # once, from your computer
bash /var/root/rosetta.sh on        # moves the files in, runs an x86_64 program, and moves them out again if that fails
bash /var/root/rosetta.sh status    # ROSETTA-STATE: ON, OFF or MIXED
bash /var/root/rosetta.sh off
```

Every command can be repeated. In single-user mode, mount the Data volume first and use `on-nocheck` or `off`. On payloads with the gate closed, x86_64 programs fail with "Bad CPU type" even when the files are in. Don't boot payloads with the gate open from before the 4 KB page fix while the files are in: macOS starts an x86_64 service of its own (`CarbonComponentScannerXPC`), and that hangs (`sync2-2`).

## Running a test

| Boot argument | Default | What it does |
|---|---|---|
| `malum_flagm_patch=N` | 3 | Bit 0: emulate FlagM, FJCVTZS and FRINT32/64 in the EL0 vector (`flagm_fast.S`). Bit 1: replace FlagM instructions whose flags are never read by NOPs. 0 sends every trap through XNU to the shim |
| `malum_rosetta_cpu=N` | 3 | The CPU all x86_64 threads are bound to. Capped at the last CPU, and at 63 |

The steps started from Cam396's in [ProjectMalum #44](https://github.com/Cam396/ProjectMalum/issues/44#issuecomment-7932985408). Rosetta runs with the default `malum_flagm_patch` too (`shared-1`, `shared-2`).

```bash
MALUM_EL2_ROSETTA_AIDR=1 harness/astra-pack --macos --desktop
```

Without `MALUM_EL2_ROSETTA_AIDR=1`, x86_64 programs fail with "Bad CPU type". Work over the serial console.

1. Copy `cputicks` to macOS (`bench/io/build.sh` builds it).
2. Run `rosetta.sh on-nocheck`. It moves `libRosettaRuntime` and the links `runtime`, `translate_tool` and `debugserver` from `/var/root/rosetta-off` to `/Library/Apple/usr/libexec/oah`; `RosettaLinux` is already there.
3. Start `cputicks 60 3 63` in the background, writing to a file, then run `arch -x86_64 /usr/bin/true` in the background too. macOS may start x86_64 services of its own, and when they hang, so do `ps` and `killall`.
4. Run `rosetta.sh off` before the power cycle.

If a CPU stops, its tick total reads 0. Pack with `--watch`: about 200 and 245 seconds after the EL2 stub starts, every CPU prints where it is, even with interrupts masked. The program must be hung by then. Don't run `spindump` during a hang: it has to pause every CPU, and the kernel panicked in the same second (`sync3-2`).

`malum/tests/pi/cpuload.c`, Malum's own probe, prints percentages, so a stopped CPU and an idle one both read 0%.

Malum also patches Apple's translator for scalar SSE results (`rosetta_nep_patch.py`, not imported here). We haven't seen wrong ones: 5000 steps of `+ - * / sqrt` in x86_64 `perl` and `awk` print the same digits as on arm64 (`shared-1`, `shared-2`). That covers only what those two programs use.
