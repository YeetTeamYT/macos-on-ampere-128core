/* SPDX-License-Identifier: GPL-3.0-or-later */
/* clocks SECONDS: waits until mach_absolute_time() says SECONDS have passed, then prints what the other clocks gained.
 * Run it under `time`: the real time tells whether the clock runs at the right speed. Built for arm64 and, to check
 * Rosetta 2, for x86_64 (clocks-x86_64). macOS only. */
typedef unsigned long long u64;
struct timebase {
    unsigned int numer, denom;
};
int printf(const char *, ...);
int atoi(const char *);
int usleep(unsigned int);
u64 mach_absolute_time(void);
int mach_timebase_info(struct timebase *);
u64 clock_gettime_nsec_np(int);

static u64 counter(void) {
#ifdef __x86_64__
    unsigned int lo, hi;
    __asm__ volatile("lfence\nrdtsc" : "=a"(lo), "=d"(hi));
    return (u64)hi << 32 | lo;
#else
    u64 v;
    __asm__ volatile("isb\nmrs %0, cntvct_el0" : "=r"(v));
    return v;
#endif
}

int main(int argc, char **argv) {
    enum { REALTIME = 0, MONOTONIC_RAW = 4 };
    struct timebase tb;
    if (argc < 2 || mach_timebase_info(&tb)) return 2;
    u64 want = (u64)atoi(argv[1]) * 1000000000u * tb.denom / tb.numer;
    u64 mach = mach_absolute_time(), real = clock_gettime_nsec_np(REALTIME), raw = clock_gettime_nsec_np(MONOTONIC_RAW);
    u64 ticks = counter(), now;
    while ((now = mach_absolute_time()) - mach < want) usleep(1000);
    ticks = counter() - ticks;
    real = clock_gettime_nsec_np(REALTIME) - real;
    raw = clock_gettime_nsec_np(MONOTONIC_RAW) - raw;
    printf("timebase %u/%u  mach %llu ms  realtime %llu ms  monotonic_raw %llu ms  counter %llu kHz\n", tb.numer, tb.denom,
           (now - mach) * tb.numer / tb.denom / 1000000, real / 1000000, raw / 1000000,
           ticks / ((now - mach) * tb.numer / tb.denom / 1000000));
    return 0;
}
