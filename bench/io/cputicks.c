/* SPDX-License-Identifier: GPL-3.0-or-later */
/* cputicks SECONDS CPU [CPU...]: once a second, the busy and total ticks each named CPU gained, and how many of the
 * other CPUs gained none. A total of 0 means the CPU's clock accounting stopped, which a percentage would hide.
 * macOS only. */
typedef unsigned int u32;
int printf(const char *, ...);
int atoi(const char *);
int usleep(u32);
extern struct __sFILE *__stdoutp;
int fflush(struct __sFILE *);
u32 mach_host_self(void);
extern u32 mach_task_self_;
int host_processor_info(u32 host, int flavor, u32 *cpus, int **info, u32 *count);
int vm_deallocate(u32 task, unsigned long address, unsigned long size);

enum { CPU_LOAD_INFO = 2, STATES = 4, IDLE = 2, MAX_CPUS = 256 }; /* PROCESSOR_CPU_LOAD_INFO: user, system, idle, nice */

static u32 sample(u32 ticks[MAX_CPUS][STATES]) {
    u32 cpus, count;
    int *info;
    if (host_processor_info(mach_host_self(), CPU_LOAD_INFO, &cpus, &info, &count)) return 0;
    if (cpus > MAX_CPUS) cpus = MAX_CPUS;
    for (u32 i = 0; i < cpus * STATES; i++) ticks[i / STATES][i % STATES] = (u32)info[i];
    vm_deallocate(mach_task_self_, (unsigned long)info, count * sizeof(int));
    return cpus;
}

int main(int argc, char **argv) {
    static u32 t[2][MAX_CPUS][STATES];
    if (argc < 3) return 2;
    u32 n = sample(t[0]);
    for (int s = 1; s <= atoi(argv[1]); s++) {
        usleep(1000000);
        if (!n || sample(t[s & 1]) != n) return 1;
        u32 stopped = 0;
        printf("%3d s", s);
        for (u32 c = 0; c < n; c++) {
            u32 total = 0, idle = 0, named = 0;
            for (int k = 0; k < STATES; k++) total += t[s & 1][c][k] - t[!(s & 1)][c][k];
            idle = t[s & 1][c][IDLE] - t[!(s & 1)][c][IDLE];
            for (int a = 2; a < argc; a++) named |= (u32)atoi(argv[a]) == c;
            if (named) printf("  cpu%u %u/%u", c, total - idle, total);
            else stopped += total == 0;
        }
        printf("  others stopped: %u\n", stopped);
        fflush(__stdoutp);
    }
    return 0;
}
