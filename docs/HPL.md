# HPL (Linpack) on macOS

How we ran HPL 2.3 on macOS 27.2.1 on the Thelio Astra with 48 CPUs (M11), and what it measured. macOS here has no compiler, MPI or Homebrew, so HPL is cross-built on Linux. It runs as one MPI rank and gets its threads from Apple's Accelerate BLAS, which works on the Neoverse N1.

This differs from [geerlingguy/top500-benchmark](https://github.com/geerlingguy/top500-benchmark), which uses OpenMPI with OpenBLAS and one rank per core. The HPL sources are the same, but the numbers are not directly comparable.

## What is in `bench/hpl/`

| File | What |
|---|---|
| `build.sh` | Downloads HPL 2.3 from netlib, checks its SHA-256, compiles it for `arm64-apple-macos27` and links `xhpl` |
| `include/` | The few C library declarations HPL needs, standing in for Apple's SDK headers, which we don't have on Linux |
| `mpi1.c`, `include/mpi.h` | MPI for one rank. With a 1 × 1 process grid HPL sends no messages; a send or receive would abort with a message |
| `libSystem.tbd`, `Accelerate.tbd` | The libraries `xhpl` links to on the Mac, so `ld64.lld` can link without the SDK |
| `HPL.dat` | The input: N = 40000, NB = 256, P = Q = 1 |

HPL itself is not in this repo. Its license (BSD-style, with an advertising clause) asks that materials mentioning it acknowledge the University of Tennessee's Innovative Computing Laboratory: *This product includes software developed at the University of Tennessee, Knoxville, Innovative Computing Laboratory.*

## Step by step

1. Boot macOS with more than 32 CPUs and the desktop, from the repo on the Linux host (see [README.md](../README.md#test-loop)):

   ```bash
   harness/astra-build
   harness/astra-gpu
   harness/astra-pack --macos --desktop --cpus 48
   harness/astra-cycle NAME build/efi '^ALL-DONE=42|panic\(cpu' 14400 &
   harness/astra-desktop    # once macOS answers on ssh
   ```

2. Build HPL on the Linux host. It needs `clang`, `ld64.lld` and `curl`, the same as `malum/altra-setup/build-tools.sh`:

   ```bash
   bench/hpl/build.sh build/hpl
   ```

3. Copy it to the Mac, into the desktop user's home:

   ```bash
   ssh root@astra-macos 'mkdir -p /Users/astra/hpl'
   scp build/hpl/xhpl build/hpl/HPL.dat root@astra-macos:/Users/astra/hpl/
   ssh root@astra-macos 'chown -R astra:staff /Users/astra/hpl'
   ```

   The Mac's disk keeps it across boots, so this is needed only once.

4. On the Mac, open Terminal and Activity Monitor (Window > CPU History shows every core), then run:

   ```bash
   cd ~/hpl
   ./xhpl
   ```

   It prints the parameters, then about 80 s later the result line and `PASSED`. For a longer run that fills the graphs for about 9 minutes, change the line `40000        Ns` in `HPL.dat` to `80000` (51 GB of RAM).

From the Linux host the same run is `ssh root@astra-macos 'cd /Users/astra/hpl && ./xhpl'`. Don't use `nohup` there: on this system it fails with `can't detach from console` and HPL never starts.

## Results

macOS 27.2.1 (26B131), `--cpus 48 --desktop`, 256 GiB for macOS, boot `m11-desk48-20261218-091904` (branch `m11-cpus`, commit 5814c55 for the kernel patch). Other processes used about 4 of the 48 cores during the runs (`imagent`, `axassetsd`, WindowServer).

| N | NB | P × Q | Time | Gflops | Scaled residual |
|---|---|---|---|---|---|
| 2000 | 256 | 1 × 1 | 0.08 s | 68.6 | 4.12e-03 PASSED |
| 40000 | 256 | 1 × 1 | 76.45 s | 558.1 | 7.77e-04 PASSED |
| 80000 | 256 | 1 × 1 | 535.37 s | 637.6 | 6.07e-04 PASSED |

The N = 80000 run in full:

```
T/V                N    NB     P     Q               Time                 Gflops
--------------------------------------------------------------------------------
WR11C2R4       80000   256     1     1             535.37             6.3759e+02
HPL_pdgesv() start time Fri Dec 18 07:42:01 2026

HPL_pdgesv() end time   Fri Dec 18 07:50:57 2026

--------------------------------------------------------------------------------
||Ax-b||_oo/(eps*(||A||_oo*||x||_oo+||b||_oo)*N)=   6.07264098e-04 ...... PASSED
```

The other parameters, the same for all runs: PMAP row-major, PFACT Right, NBMIN 4, NDIV 2, RFACT Crout, BCAST 1ringM, DEPTH 1, SWAP mix (threshold 64), L1 and U transposed, EQUIL yes, ALIGN 8.

For scale: 48 Neoverse N1 cores at 3.0 GHz, each with two 128-bit FMA units (8 double-precision flops a cycle), peak at 1,152 Gflops. 637.6 is 55% of that. Before HPL, a plain `cblas_dgemm` of 2000 × 2000 ran at about 495 Gflops, using about 21 cores' worth of CPU time.

Temperatures from the BMC (`ipmitool sdr type Temperature`, read-only) during the N = 80000 run: SoC 70-72 °C, hottest DIMM 90 °C (C1), voltage regulators 55-59 °C. All read `ok`; their upper-critical threshold is 105 °C. The BMC drives the fans by itself: FAN1 at 1,400 RPM, audibly faster under load.
