/* SPDX-License-Identifier: MIT */
/* Darwin libc declarations HPL uses, from the C and POSIX prototypes. */
#pragma once
#include <stddef.h>
char *strcpy(char *, const char *); char *strncpy(char *, const char *, size_t); size_t strlen(const char *);
int strcmp(const char *, const char *); int strncmp(const char *, const char *, size_t);
void *memcpy(void *, const void *, size_t); void *memset(void *, int, size_t); char *strcat(char *, const char *);
