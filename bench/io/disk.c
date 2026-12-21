// SPDX-License-Identifier: GPL-3.0-or-later
/* Raw block-device throughput, the same code on Linux and macOS.
 * Usage: disk DEVICE MODE BLOCK_KIB SPAN_MIB SECONDS THREADS
 *   MODE: seqread, seqwrite, randread, randwrite. Offsets stay inside the first SPAN_MIB of DEVICE.
 *   WRITES DESTROY THE DEVICE'S CONTENTS: give it a partition made for this.
 * Bypasses the page cache: O_DIRECT on Linux, F_NOCACHE (and a raw /dev/rdisk) on macOS. Writes end with a flush of
 * the drive's cache, counted in the time. Each thread has one request in flight, like fio's numjobs with iodepth 1. */
#include "port.h"

struct job {
    int fd, write, random;
    size_t block;
    uint64_t span_blocks, first, stride, deadline, done, lat_ns;
    unsigned char *buf;
    int err;
};

static void *run(void *p) {
    struct job *j = p;
    uint64_t x = 0x9e3779b97f4a7c15ull ^ (j->first * 0xbf58476d1ce4e5b9ull), n = j->first;
    while (now_ns() < j->deadline) {
        uint64_t blk;
        if (j->random) {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17; /* xorshift64 */
            blk = x % j->span_blocks;
        } else {
            blk = n % j->span_blocks;
            n += j->stride;
        }
        uint64_t t = now_ns();
        ssize_t r = j->write ? pwrite(j->fd, j->buf, j->block, (off_t)(blk * j->block))
                             : pread(j->fd, j->buf, j->block, (off_t)(blk * j->block));
        j->lat_ns += now_ns() - t;
        if (r != (ssize_t)j->block) {
            j->err = r < 0 ? errno : -1;
            break;
        }
        j->done++;
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc != 7) {
        fprintf(stderr, "usage: %s DEVICE seqread|seqwrite|randread|randwrite BLOCK_KIB SPAN_MIB SECONDS THREADS\n",
                argv[0]);
        return 2;
    }
    const char *mode = argv[2];
    int write = !strcmp(mode, "seqwrite") || !strcmp(mode, "randwrite");
    int random = !strcmp(mode, "randread") || !strcmp(mode, "randwrite");
    if (!write && !random && strcmp(mode, "seqread")) return fprintf(stderr, "bad mode %s\n", mode), 2;
    size_t block = (size_t)atoi(argv[3]) << 10;
    uint64_t span = strtoull(argv[4], NULL, 10) << 20;
    double secs = atof(argv[5]);
    int threads = atoi(argv[6]);
    if (!block || span < block || secs <= 0 || threads < 1 || threads > 256) return fprintf(stderr, "bad args\n"), 2;
#ifdef __APPLE__
    int fd = open(argv[1], write ? O_RDWR : O_RDONLY);
    if (fd >= 0 && fcntl(fd, F_NOCACHE, 1) < 0) return fprintf(stderr, "F_NOCACHE: %s\n", strerror(errno)), 1;
#else
    int fd = open(argv[1], (write ? O_RDWR : O_RDONLY) | O_DIRECT);
#endif
    if (fd < 0) return fprintf(stderr, "%s: %s\n", argv[1], strerror(errno)), 1;
    struct job jobs[256];
    pthread_t tid[256];
    uint64_t start = now_ns();
    for (int i = 0; i < threads; i++) {
        struct job *j = &jobs[i];
        memset(j, 0, sizeof *j);
        j->fd = fd;
        j->write = write;
        j->random = random;
        j->block = block;
        j->span_blocks = span / block;
        j->first = (uint64_t)i;
        j->stride = (uint64_t)threads;
        j->deadline = start + (uint64_t)(secs * 1e9);
        if (posix_memalign((void **)&j->buf, 16384, block)) return fprintf(stderr, "no memory\n"), 1;
        for (size_t k = 0; k < block; k++) j->buf[k] = (unsigned char)(k * 131u + (unsigned)i * 7u + 1u); /* not zeros */
        pthread_create(&tid[i], NULL, run, j);
    }
    uint64_t ops = 0, lat = 0;
    for (int i = 0; i < threads; i++) {
        pthread_join(tid[i], NULL);
        if (jobs[i].err) fprintf(stderr, "thread %d: error %d\n", i, jobs[i].err);
        ops += jobs[i].done;
        lat += jobs[i].lat_ns;
    }
    if (write) {
#ifdef __APPLE__
        fcntl(fd, F_FULLFSYNC);
#else
        fdatasync(fd);
#endif
    }
    double t = (double)(now_ns() - start) / 1e9;
    close(fd);
    printf("%s block %zu KiB threads %d: %.1f MB/s, %.0f IOPS, mean latency %.1f us (%llu ops in %.2f s)\n", mode,
           block >> 10, threads, (double)ops * (double)block / t / 1e6, (double)ops / t,
           ops ? (double)lat / (double)ops / 1e3 : 0.0, (unsigned long long)ops, t);
    return 0;
}
