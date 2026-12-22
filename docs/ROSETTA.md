# Testing Rosetta 2 on the Altra

Not working yet. On Malum `4c51467`, every x86_64 exec hung with Apple's runtime and the cryptex installed (`sync2-1`..`3` in [BRINGUP-LOG.md](BRINGUP-LOG.md)). `malum/` is now at `f67b762`, which adds the two boot arguments this plan needs. Nothing here has run on the Astra yet.

The steps are Cam396's, from [ProjectMalum #44](https://github.com/Cam396/ProjectMalum/issues/44#issuecomment-7932985408), as [ROADMAP.md](../ROADMAP.md) on `m15-llama` summarizes them.

| Boot argument | Default | What it does |
|---|---|---|
| `malum_flagm_patch=N` | 3 | Bit 0: emulate FlagM, FJCVTZS and FRINT32/64 in the EL0 vector (`flagm_fast.S`). Bit 1: replace FlagM instructions whose flags are never read by NOPs. 0 sends every trap through XNU to the shim, as `4c51467` did |
| `malum_rosetta_cpu=N` | 3 | The CPU all x86_64 threads are bound to. Capped at the last CPU, and at 63 |

## Before the Rosetta boots

`malum_flagm_patch` defaults to 3, so native JavaScript uses the new vector path on every boot. The NVMe driver changed too. Boot the plain payload first, with Rosetta's runtime still in `/var/root/rosetta-off`:

```bash
harness/astra-pack --macos --desktop
harness/astra-cycle sync3-1 build/efi
```

- `inject_el1_shim.py` prints `EL0 sync vector newly patched`. It also changes one AMFI instruction for translated code signatures. It checks both sites and stops if the kernel differs.
- The serial log has `[malum:trap] flagm: fast=1 nop=1`, `63 I/O waiters poll the CQ` and `matches the macOS drive`.
- `el0_simd_probe` matches in all 15 cases, and `jsc` and Safari run with the JIT, as in `sync2-1`.
- `bench/io/disk-suite.sh` is near `sync2-4`: 157654 random read IOPS and 201216 write with 32 threads, and `verify` finds 0 wrong.

## The Rosetta boots

The payload needs the exec gate, or x86_64 programs fail with "Bad CPU type". Log in over the serial console: the network went down with the xHCI before.

| Boot | Extra boot arguments | If `arch -x86_64 /usr/bin/true` exits 0 |
|---|---|---|
| `sync3-2` | `malum_flagm_patch=0` | The hang was fixed between `4c51467` and `f67b762`, outside the vector path. Boot with the default to test that path |
| `sync3-3` | `malum_flagm_patch=0 malum_rosetta_cpu=63` | Something about CPU 3 was the cause |
| `sync3-4` | the arguments of `sync3-3` | Not expected to: run `cpuload` during the hang, to see whether the bound CPU still ticks |

```bash
MALUM_EL2_ROSETTA_AIDR=1 harness/astra-pack --macos --desktop --extra-args="malum_flagm_patch=0"
```

1. Build `malum/tests/pi/cpuload.c` for arm64 and copy it over before the runtime goes back.
2. After login, move the runtime from `/var/root/rosetta-off` back to `/Library/Apple/usr/libexec/oah`. Check what is in `rosetta-off` first: how it was moved isn't recorded.
3. Run `arch -x86_64 /usr/bin/true` in the background. macOS may start x86_64 services of its own as soon as the runtime is back, and in `sync2-2` those hung `ps` and `killall`.
4. If it hangs, run `cpuload 3` a few times. The bound CPU at 100% means a thread spins there; at 0%, the thread is not being run.
5. Move the runtime back to `/var/root/rosetta-off` and `sync` before the power cycle. Otherwise the next boot hangs at login.

Once it works, scalar SSE results stay wrong until Apple's translator is patched too (`rosetta_nep_patch.py` in Malum, not imported here).
