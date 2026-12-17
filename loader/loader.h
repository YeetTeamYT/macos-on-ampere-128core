/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LOADER_H
#define LOADER_H

#include <efi.h>

typedef UINT8 u8;
typedef UINT16 u16;
typedef UINT32 u32;
typedef UINT64 u64;

extern EFI_SYSTEM_TABLE *st;
extern EFI_BOOT_SERVICES *bs;

/* ACPI fields are not naturally aligned, so read them bytewise. */
u64 rd(const u8 *p, unsigned off, unsigned bytes);
#define rd8(p, o) ((u32)rd(p, o, 1))
#define rd16(p, o) ((u32)rd(p, o, 2))
#define rd32(p, o) ((u32)rd(p, o, 4))
#define rd64(p, o) rd(p, o, 8)

/* %s char string, %x hex with 0x, %u decimal. Numbers must be u64: use U(). */
void print(const char *fmt, ...);
#define U(x) ((u64)(x))

#define sysreg(r) ({ u64 v_; __asm__ volatile("mrs %0, " #r : "=r"(v_)); v_; })

const u8 *find_xsdt(void);
/* Table with this 4-character signature, or NULL. */
const u8 *find_acpi(const char *sig);

void inventory(void);

/* Boots \EFI\malum\payload.bin. Returns only if there is none (EFI_NOT_FOUND) or on failure. */
EFI_STATUS boot_payload(EFI_HANDLE image);

/* RAM that is free now, or after ExitBootServices() if `later`. */
static inline int ram_usable(u32 type, int later)
{
	return type == EfiConventionalMemory ||
	       (later && type >= EfiLoaderCode && type <= EfiBootServicesData);
}

#endif
