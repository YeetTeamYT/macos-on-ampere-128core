// SPDX-License-Identifier: GPL-3.0-or-later
/* Thread wakeup latency: PAIRS pairs of threads pass one byte back and forth over two pipes, so every round
 * trip is two blocking reads, each ended by the other thread's write. Prints the mean round trip and the mean
 * per wakeup (half of it), so the same binary compares macOS and Linux on one machine.
 * Usage: wake PAIRS SECONDS */
#include "port.h"
#ifdef __APPLE__
int pipe(int[2]);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
#endif

struct pair {
    int ping[2], pong[2];
    double seconds;
    uint64_t trips, ns;
};

static void *echo(void *arg) {
    struct pair *p = arg;
    char c;
    while (read(p->ping[0], &c, 1) == 1 && c != 0)
        if (write(p->pong[1], &c, 1) != 1) break;
    return NULL;
}

static void *drive(void *arg) {
    struct pair *p = arg;
    char c = 1;
    const uint64_t start = now_ns(), stop = start + (uint64_t)(p->seconds * 1e9);
    uint64_t now = start;
    while (now < stop) {
        if (write(p->ping[1], &c, 1) != 1 || read(p->pong[0], &c, 1) != 1) break;
        ++p->trips;
        now = now_ns();
    }
    p->ns = now - start;
    c = 0;
    (void)write(p->ping[1], &c, 1);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s PAIRS SECONDS\n", argv[0]);
        return 2;
    }
    const int n = atoi(argv[1]);
    if (n < 1 || n > 64) return 2;
    static struct pair pairs[64];
    pthread_t threads[128];
    for (int i = 0; i < n; ++i) {
        if (pipe(pairs[i].ping) || pipe(pairs[i].pong)) {
            fprintf(stderr, "pipe: %s\n", strerror(errno));
            return 1;
        }
        pairs[i].seconds = atof(argv[2]);
        pthread_create(&threads[2 * i], NULL, echo, &pairs[i]);
        pthread_create(&threads[2 * i + 1], NULL, drive, &pairs[i]);
    }
    uint64_t trips = 0, ns = 0;
    for (int i = 0; i < n; ++i) {
        pthread_join(threads[2 * i + 1], NULL);
        pthread_join(threads[2 * i], NULL);
        trips += pairs[i].trips;
        ns += pairs[i].ns;
    }
    const double rt_us = trips ? (double)ns / (double)trips / 1e3 : 0.0;
    printf("wake pairs %d: %llu round trips, mean round trip %.1f us, %.1f us per wakeup\n", n,
           (unsigned long long)trips, rt_us, rt_us / 2.0);
    return 0;
}
