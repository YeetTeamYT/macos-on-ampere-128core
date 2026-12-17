/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "loader.h"
#include <stdarg.h>

/* GCC may emit calls to these even when freestanding. */
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n)
{
	u8 *dp = d;
	const u8 *sp = s;

	while (n--)
		*dp++ = *sp++;
	return d;
}

void *memset(void *d, int c, __SIZE_TYPE__ n)
{
	u8 *dp = d;

	while (n--)
		*dp++ = (u8)c;
	return d;
}

u64 rd(const u8 *p, unsigned off, unsigned bytes)
{
	u64 v = 0;

	while (bytes--)
		v = v << 8 | p[off + bytes];
	return v;
}

static CHAR16 line[256];
static unsigned line_len;

static void flush(void)
{
	line[line_len] = 0;
	st->ConOut->OutputString(st->ConOut, line);
	line_len = 0;
}

static void putch(char c)
{
	if (line_len >= 250)
		flush();
	if (c == '\n')
		line[line_len++] = '\r';
	line[line_len++] = (u8)c;
	if (c == '\n')
		flush();
}

static void putnum(u64 v, unsigned base)
{
	char buf[20];
	int n = 0;

	do {
		buf[n++] = "0123456789abcdef"[v % base];
		v /= base;
	} while (v);
	while (n)
		putch(buf[--n]);
}

void print(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	for (; *fmt; fmt++) {
		if (*fmt != '%') {
			putch(*fmt);
			continue;
		}
		switch (*++fmt) {
		case 's':
			for (const char *s = va_arg(ap, const char *); *s; s++)
				putch(*s);
			break;
		case 'x':
			print("0x");
			putnum(va_arg(ap, u64), 16);
			break;
		case 'u':
			putnum(va_arg(ap, u64), 10);
			break;
		}
	}
	va_end(ap);
}
static int guid_eq(const EFI_GUID *a, const EFI_GUID *b)
{
	const u8 *x = (const u8 *)a, *y = (const u8 *)b;

	for (unsigned i = 0; i < sizeof(*a); i++)
		if (x[i] != y[i])
			return 0;
	return 1;
}

const u8 *find_xsdt(void)
{
	static const EFI_GUID acpi20 = ACPI_20_TABLE_GUID;

	for (UINTN i = 0; i < st->NumberOfTableEntries; i++) {
		EFI_CONFIGURATION_TABLE *t = &st->ConfigurationTable[i];

		if (guid_eq(&t->VendorGuid, &acpi20)) {
			const u8 *rsdp = t->VendorTable;

			return (const u8 *)rd64(rsdp, 24);
		}
	}
	return NULL;
}

const u8 *find_acpi(const char *sig)
{
	const u8 *xsdt = find_xsdt();
	u32 len = xsdt ? rd32(xsdt, 4) : 0;

	for (u32 o = 36; o + 8 <= len; o += 8) {
		const u8 *t = (const u8 *)rd64(xsdt, o);

		if (rd32(t, 0) == rd32((const u8 *)sig, 0))
			return t;
	}
	return NULL;
}
