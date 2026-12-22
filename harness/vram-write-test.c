// SPDX-License-Identifier: GPL-3.0-or-later
// Usage: vram-write-test /sys/bus/pci/devices/ADDRESS, as root, with the card posted and no driver bound.
// Writes test patterns to VRAM through a plain and a write-combined mapping, reads them back through the plain one.
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#define AT 0xe800000ul // 232 MiB in: past everything the tool uses
#define LEN 0x100000ul
static volatile uint8_t *map(const char *dev, const char *f) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", dev, f);
    int fd = open(p, O_RDWR | O_SYNC); if (fd < 0) { perror(p); exit(1); }
    void *m = mmap(0, LEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, AT); if (m == MAP_FAILED) { perror("mmap"); exit(1); }
    return m;
}
static void sync_(void) { __asm__ volatile("dsb sy" ::: "memory"); }
static void check(const char *what, volatile uint32_t *r, const uint32_t *want, unsigned n) {
    unsigned bad = 0, zero = 0; 
    for (unsigned i = 0; i < n; i++) { uint32_t v = r[i];
        if (v != want[i]) { if (bad++ < 6) printf("    [%u] 0x%08x want 0x%08x\n", i, v, want[i]); zero += v == 0; } }
    printf("  %-34s %u of %u dwords wrong (%u read 0)\n", what, bad, n, zero);
}
int main(int c, char **v) {
    if (c != 2) return fprintf(stderr, "usage: vram-write-test DEVICE_DIR\n"), 2;
    volatile uint32_t *plain = (void *)map(v[1], "resource0"), *wc = (void *)map(v[1], "resource0_wc");
    unsigned n = LEN / 4; uint32_t *want = malloc(LEN);
    for (int k = 0; k < 2; k++) {
        volatile uint32_t *w = k ? wc : plain; printf("%s mapping\n", k ? "write-combined" : "plain");
        for (unsigned i = 0; i < n; i++) plain[i] = 0xaaaaaaaa;
        sync_();
        for (unsigned i = 0; i < n; i++) want[i] = 0x10000000 + i, w[i] = want[i];
        sync_(); check("dwords in order", plain, want, n);
        for (unsigned i = 0; i < n; i++) want[i] = 0, w[i] = 0;
        for (unsigned i = 0; i < n; i++) if ((i * 2654435761u >> 28) < 6) w[i] = want[i] = 0x20000000 + i;
        sync_(); check("zeros, then scattered dwords", plain, want, n);
        for (unsigned i = 0; i < n; i++) want[i] = 0, w[i] = 0;
        for (unsigned j = 0; j + 512 <= n; j += 512) // like a queue descriptor: out of order, some fields twice
            for (unsigned i = 0; i < 128; i++) { unsigned x = j + (i * 37 & 127) + 128; w[x] = 0x30000000 + x; want[x] = 0x30000000 + x;
                if (!(i % 9)) { w[x] = 0x40000000 + x; want[x] = 0x40000000 + x; } }
        sync_(); check("descriptor-like stores", plain, want, n);
        for (unsigned i = 0; i < n / 2; i++) { ((volatile uint64_t *)w)[i] = 0x5000000050000000ull + ((uint64_t)i << 32) + i; want[2 * i] = want[2 * i + 1] = 0x50000000 + i; }
        sync_(); check("8-byte stores", plain, want, n);
    }
}
