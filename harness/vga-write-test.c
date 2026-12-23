// SPDX-License-Identifier: GPL-3.0-or-later
// Usage: vga-write-test /sys/bus/pci/devices/ADDRESS [BASE], as root, on Linux. BASE: BAR 0's address, for /dev/mem.
// Times full-screen writes (1920x1080, 32 bits) to the BMC's VGA by mapping and store size, and checks the pixels.
#define _GNU_SOURCE
#include <arm_neon.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define LEN (1920ul * 1080 * 4)
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static void store8(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 8)
        __asm__ volatile("ldr x9, [%1]\n str x9, [%0]" ::"r"(d + i), "r"(s + i) : "x9", "memory");
}
/* what a kernel built without FP registers can do */
static void pair8(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 16)
        __asm__ volatile("ldp x9, x10, [%1]\n stp x9, x10, [%0]" ::"r"(d + i), "r"(s + i) : "x9", "x10", "memory");
}
static void store16(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 16)
        __asm__ volatile("ldr q0, [%1]\n str q0, [%0]" ::"r"(d + i), "r"(s + i) : "v0", "memory");
}
static void store32(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 32)
        __asm__ volatile("ldp q0, q1, [%1]\n stp q0, q1, [%0]" ::"r"(d + i), "r"(s + i) : "v0", "v1", "memory");
}
static void store64(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 64)
        __asm__ volatile("ld1 {v0.2d-v3.2d}, [%1]\n st1 {v0.2d-v3.2d}, [%0]" ::"r"(d + i), "r"(s + i) : "v0", "v1", "v2", "v3", "memory");
}
/* a changed 8-byte word every 64 bytes: the worst case for writing only what changed */
static void sparse(uint8_t *d, const uint8_t *s) {
    for (size_t i = 0; i < LEN; i += 64)
        __asm__ volatile("ldr x9, [%1]\n str x9, [%0]" ::"r"(d + i), "r"(s + i) : "x9", "memory");
}
static void pin(int cpu) {
    cpu_set_t one;
    CPU_ZERO(&one);
    CPU_SET(cpu, &one);
    sched_setaffinity(0, sizeof one, &one);
}
/* Each write waits about as long as the last, so do several cores write more at once? */
struct part { uint8_t *d; const uint8_t *s; size_t at, end; int cpu; pthread_barrier_t *go; };
static void *write_part(void *arg) {
    struct part *p = arg;
    pin(p->cpu);
    pthread_barrier_wait(p->go);
    for (size_t i = p->at; i < p->end; i += 16)
        __asm__ volatile("ldp x9, x10, [%1]\n stp x9, x10, [%0]" ::"r"(p->d + i), "r"(p->s + i) : "x9", "x10", "memory");
    __asm__ volatile("dsb sy" ::: "memory");
    return NULL;
}
static void cores(const char *path) {
    int fd = open(path, O_RDWR | O_SYNC);
    uint8_t *d = fd < 0 ? MAP_FAILED : mmap(0, LEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (d == MAP_FAILED) return;
    uint32_t *want = aligned_alloc(64, LEN);
    for (int n = 1; n <= 16; n *= 2) {
        double best = 1e9;
        for (unsigned r = 0; r < 5; r++) {
            for (size_t i = 0; i < LEN / 4; i++) want[i] = (uint32_t)(i * 2654435761u) + r * 77 + n;
            pthread_barrier_t go;
            pthread_barrier_init(&go, NULL, n + 1);
            pthread_t t[16];
            struct part p[16];
            for (int k = 0; k < n; k++) {
                p[k] = (struct part){d, (uint8_t *)want, LEN / 64 * k / n * 64, LEN / 64 * (k + 1) / n * 64, 16 + k, &go};
                pthread_create(&t[k], NULL, write_part, &p[k]);
            }
            pthread_barrier_wait(&go);
            double a = now();
            for (int k = 0; k < n; k++) pthread_join(t[k], NULL);
            (void)*(volatile uint32_t *)d;
            a = now() - a;
            best = a < best ? a : best;
        }
        size_t bad = 0;
        for (size_t i = 0; i < LEN / 8; i++) bad += ((volatile uint64_t *)d)[i] != ((uint64_t *)want)[i];
        printf("8-byte pairs from %2d cores: best %6.2f ms, %6.1f MB/s, %zu words wrong\n", n, best, LEN / best / 1e3, bad);
        fflush(stdout);
    }
}
static void run(const char *map, const char *path, off_t at) {
    int fd = open(path, O_RDWR | O_SYNC);
    uint8_t *d = fd < 0 ? MAP_FAILED : mmap(0, LEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, at);
    if (d == MAP_FAILED) {
        printf("%s: %s\n", map, strerror(errno));
        if (fd >= 0) close(fd);
        return;
    }
    static const struct { const char *name; void (*f)(uint8_t *, const uint8_t *); size_t bytes; } t[] = {
        {"8-byte", store8, LEN}, {"8-byte pair", pair8, LEN}, {"16-byte", store16, LEN}, {"32-byte pair", store32, LEN}, {"64-byte st1", store64, LEN},
        {"8 of every 64", sparse, LEN / 8}};
    uint32_t *want = aligned_alloc(64, LEN);
    for (unsigned k = 0; k < 6; k++) {
        double best = 1e9, sum = 0;
        for (unsigned r = 0; r < 5; r++) {
            for (size_t i = 0; i < LEN / 4; i++) want[i] = (uint32_t)(i * 2654435761u) + r * 77 + k;
            double a = now();
            t[k].f(d, (uint8_t *)want);
            __asm__ volatile("dsb sy" ::: "memory");
            (void)*(volatile uint32_t *)d; /* a read waits for the posted writes ahead of it */
            a = now() - a;
            best = a < best ? a : best, sum += a;
        }
        size_t bad = 0, n = 0;
        for (size_t i = 0; i < LEN / 8; i += k == 5 ? 8 : 1, n++) bad += ((volatile uint64_t *)d)[i] != ((uint64_t *)want)[i];
        printf("%-16s %-14s best %6.2f ms, mean %6.2f ms, %6.1f MB/s, %zu of %zu words wrong\n", map, t[k].name, best, sum / 5,
               t[k].bytes / best / 1e3, bad, n);
        fflush(stdout);
    }
    free(want);
    munmap(d, LEN);
    close(fd);
}
int main(int c, char **v) {
    if (c < 2) return fprintf(stderr, "usage: vga-write-test DEVICE_DIR [BASE]\n"), 2;
    pin(8);
    char p[256];
    snprintf(p, sizeof p, "%s/resource0", v[1]);
    run("nGnRE", p, 0);
    cores(p);
    if (c > 2) run("nGnRnE", "/dev/mem", (off_t)strtoull(v[2], NULL, 0));
    snprintf(p, sizeof p, "%s/resource0_wc", v[1]);
    run("write-combined", p, 0);
}
