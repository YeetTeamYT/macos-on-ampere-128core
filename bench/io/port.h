// SPDX-License-Identifier: GPL-3.0-or-later
/* What disk.c and mem.c need from the C library. On macOS we have no SDK, so the few calls are declared here. */
#pragma once
#ifndef __APPLE__
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>

#ifdef __APPLE__
typedef long ssize_t;
typedef long long off_t;
typedef struct _opaque_pthread_t *pthread_t;
typedef struct __sFILE FILE;
extern FILE *__stderrp;
#define stderr __stderrp
int printf(const char *, ...);
int fprintf(FILE *, const char *, ...);
int fflush(FILE *);
int atoi(const char *);
double atof(const char *);
unsigned long long strtoull(const char *, char **, int);
int strcmp(const char *, const char *);
void *memset(void *, int, size_t);
int posix_memalign(void **, size_t, size_t);
void free(void *);
void exit(int);
int open(const char *, int, ...);
int close(int);
ssize_t pread(int, void *, size_t, off_t);
ssize_t pwrite(int, const void *, size_t, off_t);
int fcntl(int, int, ...);
int *__error(void);
char *strerror(int);
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
uint64_t clock_gettime_nsec_np(int);
#define errno (*__error())
#define O_RDONLY 0
#define O_RDWR 2
#define F_NOCACHE 48   /* sys/fcntl.h: no buffer cache for this file */
#define F_FULLFSYNC 51 /* sys/fcntl.h: flush the drive's own cache too */
static inline uint64_t now_ns(void) { return clock_gettime_nsec_np(6 /* CLOCK_MONOTONIC */); }
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static inline uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
#endif
