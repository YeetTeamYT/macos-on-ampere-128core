// SPDX-License-Identifier: GPL-3.0-or-later
/* Memory bandwidth, the same code on Linux and macOS: STREAM's four kernels (copy, scale, add, triad), written fresh.
 * Usage: mem THREADS [MIB_PER_ARRAY] [REPEATS]
 * Three arrays of doubles in one block, each split evenly between the threads, which touch their own slice first (so a NUMA
 * system places it near them). Prints the best rate of REPEATS for each kernel, counting bytes as STREAM does:
 * copy and scale move 2 words per element, add and triad 3. Results are checked at the end. */
#include "port.h"

static double *a, *b, *c;
static size_t n;
static int threads, repeats;
static double best[4];
static volatile unsigned arrived, phase; /* barrier */

static void barrier(void) {
    unsigned p = __atomic_load_n(&phase, __ATOMIC_ACQUIRE);
    if (__atomic_add_fetch(&arrived, 1, __ATOMIC_ACQ_REL) == (unsigned)threads) {
        __atomic_store_n(&arrived, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&phase, p + 1, __ATOMIC_RELEASE);
    } else {
        while (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) == p) __asm__ volatile("yield");
    }
}

static void *run(void *p) {
    const int id = (int)(intptr_t)p;
    const size_t lo = n * (size_t)id / (size_t)threads, hi = n * (size_t)(id + 1) / (size_t)threads;
    const double k = 3.0;
    for (size_t i = lo; i < hi; i++) a[i] = 1.0, b[i] = 2.0, c[i] = 0.0;
    for (int r = 0; r < repeats; r++) {
        for (int kern = 0; kern < 4; kern++) {
            barrier();
            uint64_t t = now_ns();
            switch (kern) {
            case 0: for (size_t i = lo; i < hi; i++) c[i] = a[i]; break;
            case 1: for (size_t i = lo; i < hi; i++) b[i] = k * c[i]; break;
            case 2: for (size_t i = lo; i < hi; i++) c[i] = a[i] + b[i]; break;
            default: for (size_t i = lo; i < hi; i++) a[i] = b[i] + k * c[i]; break;
            }
            barrier();
            if (id == 0) {
                double s = (double)(now_ns() - t) / 1e9;
                double bytes = (double)n * sizeof(double) * (kern < 2 ? 2.0 : 3.0);
                if (bytes / s > best[kern]) best[kern] = bytes / s;
            }
        }
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) return fprintf(stderr, "usage: %s THREADS [MIB_PER_ARRAY] [REPEATS]\n", argv[0]), 2;
    threads = atoi(argv[1]);
    size_t mib = argc > 2 ? (size_t)atoi(argv[2]) : 1024;
    repeats = argc > 3 ? atoi(argv[3]) : 10;
    if (threads < 1 || threads > 512 || !mib || repeats < 1) return fprintf(stderr, "bad args\n"), 2;
    n = (mib << 20) / sizeof(double);
    /* One block, the arrays staggered by 4160 bytes: arrays that start on the same address bits fight over cache sets. */
    const size_t gap = 4160 / sizeof(double);
    double *base;
    if (posix_memalign((void **)&base, 16384, (3 * n + 3 * gap) * sizeof(double))) return fprintf(stderr, "no memory\n"), 1;
    a = base;
    b = a + n + gap;
    c = b + n + gap;
    pthread_t tid[512];
    for (int i = 0; i < threads; i++) pthread_create(&tid[i], NULL, run, (void *)(intptr_t)i);
    for (int i = 0; i < threads; i++) pthread_join(tid[i], NULL);
    /* Expected values after the repeats, as STREAM checks them. */
    double ea = 1.0, eb = 2.0, ec = 0.0;
    for (int r = 0; r < repeats; r++) ec = ea, eb = 3.0 * ec, ec = ea + eb, ea = eb + 3.0 * ec;
    size_t bad = 0;
    for (size_t i = 0; i < n; i += 4093) bad += a[i] != ea || b[i] != eb || c[i] != ec;
    printf("threads %d, %zu MiB per array, best of %d: copy %.1f GB/s, scale %.1f GB/s, add %.1f GB/s, triad %.1f GB/s%s\n",
           threads, mib, repeats, best[0] / 1e9, best[1] / 1e9, best[2] / 1e9, best[3] / 1e9,
           bad ? ", RESULTS WRONG" : "");
    return bad != 0;
}
