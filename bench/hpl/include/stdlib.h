/* SPDX-License-Identifier: MIT */
/* Darwin libc declarations HPL uses, from the C and POSIX prototypes. */
#pragma once
#include <stddef.h>
void *malloc(size_t); void *calloc(size_t, size_t); void *realloc(void *, size_t); void free(void *);
void exit(int); void abort(void); int atoi(const char *); long atol(const char *); double atof(const char *);
int abs(int);
