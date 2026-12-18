/* SPDX-License-Identifier: MIT */
/* Darwin libc declarations HPL uses, written from POSIX/C prototypes and the Darwin ABI (stdout is __stdoutp). */
#pragma once
#include <stdarg.h>
#include <stddef.h>
typedef struct __sFILE FILE;
extern FILE *__stdinp, *__stdoutp, *__stderrp;
#define stdin __stdinp
#define stdout __stdoutp
#define stderr __stderrp
#define EOF (-1)
FILE *fopen(const char *, const char *); int fclose(FILE *); int fflush(FILE *);
int printf(const char *, ...); int fprintf(FILE *, const char *, ...); int sprintf(char *, const char *, ...);
int vfprintf(FILE *, const char *, va_list); int vsprintf(char *, const char *, va_list);
int sscanf(const char *, const char *, ...); int fscanf(FILE *, const char *, ...);
char *fgets(char *, int, FILE *); int fputs(const char *, FILE *); int putc(int, FILE *); int fputc(int, FILE *);
