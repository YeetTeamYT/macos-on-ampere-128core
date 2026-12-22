# Rosetta 2 on the Altra

Not working yet. The hang is fixed: x86_64 programs now start and quit at once, because Rosetta requires a 24 MHz system counter and the Altra's runs at 25 MHz.

## What was wrong: 40-bit addresses with 4 KB pages

x86_64 processes use 4 KB pages, and XNU keeps a separate `TCR_EL1` value for them. `pack_altra.py` raised the physical address limit from 40 to 48 bits only in the values for 16 KB pages. The first CPU to switch to an x86_64 process could then reach no RAM, not even its exception vectors, and faulted on the same instruction forever (`sync3-5`):

```
PC / ELR_EL1 / FAR_EL1  0xfffffe0009ec8200   the kernel's synchronous exception vector
ESR_EL1                 0x86000000           address size fault on an instruction fetch
LR                      0xfffffe000a08ad04   pmap_switch_user_ttb, just after it writes TCR_EL1
TCR_EL1                 0x3265112511         4 KB pages, 40 bits; the other CPUs have 0x356511a511
```

Two samples 51 seconds apart were the same. This comes before a thread is bound to its CPU, so `malum_rosetta_cpu=63` made no difference (`sync3-4`). With the third value patched too ([KERNEL.md](KERNEL.md#physical-address-size-needs-a-patch)), no CPU stops (`sync3-6`). The hangs in `sync2-1`..`3` looked the same from outside, but weren't sampled.

## What is wrong now: the 25 MHz counter

Every x86_64 command exits within about a second with code 134 (`sync3-6`):

```
assertion failed [__builtin_arm_rsr64("CNTFRQ_EL0") == kFreq24mhz]: Unsupported counter frequency, check value of CNTFRQ_EL0
(ThreadContext.cpp:361 init)
```

Malum runs the Pi 5's counter at 24 MHz with its own firmware file. On the Altra, firmware sets `CNTFRQ_EL0`, only the highest exception level can write it, and we don't flash firmware.

The 24 MHz is in two places of `/usr/libexec/rosetta/runtime`, the only one of Rosetta's files we scanned that reads a counter (`sync3-7`, `-rosetta-counters.txt`):

| Offset | What it does |
|---|---|
| `0x5880` | Compares `CNTFRQ_EL0` with 24000000 (`mov` and `movk` into `w9`) and asserts |
| `0x21364` | Turns counter ticks into nanoseconds: times 125 (`mov x23, #0x7d`), divided by 3 |

Skipping only the check would leave x86_64 clocks 4.2% fast. At 25 MHz a tick is 40 ns, which is 120/3, so changing three instructions could cover both: the two that load 24000000, and `#0x7d` to `#0x78`. Untested. The file is on the read-only system volume, so they would have to change in memory, as the EL1 shim already does with other instructions.

## Running a test

| Boot argument | Default | What it does |
|---|---|---|
| `malum_flagm_patch=N` | 3 | Bit 0: emulate FlagM, FJCVTZS and FRINT32/64 in the EL0 vector (`flagm_fast.S`). Bit 1: replace FlagM instructions whose flags are never read by NOPs. 0 sends every trap through XNU to the shim |
| `malum_rosetta_cpu=N` | 3 | The CPU all x86_64 threads are bound to. Capped at the last CPU, and at 63 |

The steps started from Cam396's in [ProjectMalum #44](https://github.com/Cam396/ProjectMalum/issues/44#issuecomment-7932985408). Rosetta has only run with `malum_flagm_patch=0` so far; the default is untested with it.

```bash
MALUM_EL2_ROSETTA_AIDR=1 harness/astra-pack --macos --desktop --extra-args="malum_flagm_patch=0"
```

Without `MALUM_EL2_ROSETTA_AIDR=1`, x86_64 programs fail with "Bad CPU type". Work over the serial console.

1. Copy `cputicks` to macOS (`bench/io/build.sh` builds it).
2. Move `libRosettaRuntime` and the links `runtime`, `translate_tool` and `debugserver` from `/var/root/rosetta-off` to `/Library/Apple/usr/libexec/oah`. `RosettaLinux` is already there.
3. Start `cputicks 60 3 63` in the background, writing to a file, then run `arch -x86_64 /usr/bin/true` in the background too. macOS may start x86_64 services of its own, and when they hang, so do `ps` and `killall`.
4. Move the four back to `/var/root/rosetta-off` and run `sync` before the power cycle, or the next login may hang.

If a CPU stops, its tick total reads 0. Pack with `--watch`: about 200 and 245 seconds after the EL2 stub starts, every CPU prints where it is, even with interrupts masked. The program must be hung by then. Don't run `spindump` during a hang: it has to pause every CPU, and the kernel panicked in the same second (`sync3-2`).

`malum/tests/pi/cpuload.c`, Malum's own probe, prints percentages, so a stopped CPU and an idle one both read 0%.

Scalar SSE results will stay wrong until Apple's translator is patched too (`rosetta_nep_patch.py` in Malum, not imported here).
