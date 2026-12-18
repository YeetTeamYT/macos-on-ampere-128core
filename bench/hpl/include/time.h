/* SPDX-License-Identifier: MIT */
/* Darwin libc declarations HPL uses, from the C and POSIX prototypes. */
#pragma once
typedef unsigned long clock_t;
typedef long time_t;
#define CLOCKS_PER_SEC 1000000
clock_t clock(void); time_t time(time_t *); char *ctime(const time_t *);
