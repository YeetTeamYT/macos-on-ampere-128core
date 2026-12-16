/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * MalumAmpere.efi: prints the board facts XNU and the EL2 stub need.
 * Table layouts: ACPI 6.5 (RSDP, XSDT, FADT, MADT, GTDT), PCI Firmware
 * Specification (MCFG), Microsoft SPCR specification. Byte offsets are from
 * the start of the table or entry.
 */
#include <efi.h>
#include <stdarg.h>

typedef UINT8 u8;
typedef UINT16 u16;
typedef UINT32 u32;
typedef UINT64 u64;

static EFI_SYSTEM_TABLE *st;
static EFI_BOOT_SERVICES *bs;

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

/* ACPI fields are not naturally aligned, so read them bytewise. */
static u64 rd(const u8 *p, unsigned off, unsigned bytes)
{
	u64 v = 0;

	while (bytes--)
		v = v << 8 | p[off + bytes];
	return v;
}
#define rd8(p, o) ((u32)rd(p, o, 1))
#define rd16(p, o) ((u32)rd(p, o, 2))
#define rd32(p, o) ((u32)rd(p, o, 4))
#define rd64(p, o) rd(p, o, 8)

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

/* %s char string, %x hex with 0x, %u decimal. Numbers are always u64. */
static void print(const char *fmt, ...)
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
#define U(x) ((u64)(x))

#define sysreg(r) ({ u64 v_; __asm__ volatile("mrs %0, " #r : "=r"(v_)); v_; })

static void cpu_regs(void)
{
	print("\n[cpu]\n");
	print("CurrentEL %u\n", sysreg(CurrentEL) >> 2 & 3);
	print("MPIDR_EL1 %x\n", sysreg(MPIDR_EL1));
	print("MIDR_EL1 %x\n", sysreg(MIDR_EL1));
	print("CNTFRQ_EL0 %u\n", sysreg(CNTFRQ_EL0));
	print("ID_AA64MMFR0_EL1 %x\n", sysreg(ID_AA64MMFR0_EL1));
	print("ID_AA64MMFR1_EL1 %x\n", sysreg(ID_AA64MMFR1_EL1));
	print("ID_AA64MMFR2_EL1 %x\n", sysreg(ID_AA64MMFR2_EL1));
	print("ID_AA64PFR0_EL1 %x\n", sysreg(ID_AA64PFR0_EL1));
	print("ID_AA64ISAR0_EL1 %x\n", sysreg(ID_AA64ISAR0_EL1));
	print("ID_AA64ISAR1_EL1 %x\n", sysreg(ID_AA64ISAR1_EL1));
}

static int sum_ok(const u8 *p, u32 len)
{
	u8 s = 0;

	while (len--)
		s += *p++;
	return s == 0;
}

static int guid_eq(const EFI_GUID *a, const EFI_GUID *b)
{
	const u8 *x = (const u8 *)a, *y = (const u8 *)b;

	for (unsigned i = 0; i < sizeof(*a); i++)
		if (x[i] != y[i])
			return 0;
	return 1;
}

static const u8 *find_xsdt(void)
{
	static const EFI_GUID acpi20 = ACPI_20_TABLE_GUID;

	for (UINTN i = 0; i < st->NumberOfTableEntries; i++) {
		EFI_CONFIGURATION_TABLE *t = &st->ConfigurationTable[i];

		if (guid_eq(&t->VendorGuid, &acpi20)) {
			const u8 *rsdp = t->VendorTable;

			print("RSDP %x\n", U(rsdp));
			return (const u8 *)rd64(rsdp, 24);
		}
	}
	return NULL;
}

static void madt(const u8 *t, u32 len)
{
	u32 cpus = 0, enabled = 0;

	print("\n[madt]\n");
	for (u32 o = 44; o + 2 <= len;) {
		const u8 *e = t + o;
		u32 type = rd8(e, 0), elen = rd8(e, 1);

		if (elen < 2 || o + elen > len) {
			print("bad entry at %x\n", U(o));
			break;
		}
		switch (type) {
		case 0x0b: /* GICC */
			cpus++;
			enabled += rd32(e, 12) & 1;
			print("GICC uid %u flags %x mpidr %x gicr %x gicc %x\n",
			      U(rd32(e, 8)), U(rd32(e, 12)), rd64(e, 68),
			      rd64(e, 60), rd64(e, 32));
			break;
		case 0x0c: /* GICD */
			print("GICD %x version %u\n", rd64(e, 8), U(rd8(e, 20)));
			break;
		case 0x0d: /* GIC MSI frame */
			print("GICM %x\n", rd64(e, 8));
			break;
		case 0x0e: /* GICR discovery range */
			print("GICR %x length %x\n", rd64(e, 4), U(rd32(e, 12)));
			break;
		case 0x0f: /* ITS */
			print("ITS id %u %x\n", U(rd32(e, 4)), rd64(e, 8));
			break;
		default:
			print("entry type %x length %u\n", U(type), U(elen));
		}
		o += elen;
	}
	print("GICC entries %u enabled %u\n", U(cpus), U(enabled));
}

static void spcr(const u8 *t, u32 len)
{
	(void)len;
	print("\n[spcr]\n");
	print("interface type %x\n", U(rd8(t, 36)));
	print("base %x space %u width %u access %u\n", rd64(t, 44),
	      U(rd8(t, 40)), U(rd8(t, 41)), U(rd8(t, 43)));
	print("interrupt type %x gsiv %u\n", U(rd8(t, 52)), U(rd32(t, 54)));
	print("baud code %u\n", U(rd8(t, 58)));
}

static void mcfg(const u8 *t, u32 len)
{
	print("\n[mcfg]\n");
	for (u32 o = 44; o + 16 <= len; o += 16)
		print("ECAM %x segment %u bus %u-%u\n", rd64(t, o),
		      U(rd16(t, o + 8)), U(rd8(t, o + 10)), U(rd8(t, o + 11)));
}

static void gtdt(const u8 *t, u32 len)
{
	(void)len;
	print("\n[gtdt]\n");
	print("EL1 secure gsiv %u flags %x\n", U(rd32(t, 48)), U(rd32(t, 52)));
	print("EL1 phys gsiv %u flags %x\n", U(rd32(t, 56)), U(rd32(t, 60)));
	print("EL1 virt gsiv %u flags %x\n", U(rd32(t, 64)), U(rd32(t, 68)));
	print("EL2 phys gsiv %u flags %x\n", U(rd32(t, 72)), U(rd32(t, 76)));
}

static void fadt(const u8 *t, u32 len)
{
	if (len < 131)
		return;
	print("\n[fadt]\n");
	/* Bit 0: PSCI present. Bit 1: PSCI calls use HVC, else SMC. */
	print("ARM boot arch %x\n", U(rd16(t, 129)));
}

static void acpi(void)
{
	const u8 *xsdt;
	u32 len;

	print("\n[acpi]\n");
	xsdt = find_xsdt();
	if (!xsdt) {
		print("no ACPI 2.0 table\n");
		return;
	}
	len = rd32(xsdt, 4);
	for (u32 o = 36; o + 8 <= len; o += 8) {
		const u8 *t = (const u8 *)rd64(xsdt, o);
		char sig[5] = { t[0], t[1], t[2], t[3], 0 };

		print("%s %x length %u rev %u checksum %s\n", sig, U(t),
		      U(rd32(t, 4)), U(t[8]), sum_ok(t, rd32(t, 4)) ? "ok" : "BAD");
	}
	for (u32 o = 36; o + 8 <= len; o += 8) {
		const u8 *t = (const u8 *)rd64(xsdt, o);
		u32 tlen = rd32(t, 4);

		switch (rd32(t, 0)) {
		case 0x43495041: madt(t, tlen); break; /* "APIC" */
		case 0x52435053: spcr(t, tlen); break; /* "SPCR" */
		case 0x4746434d: mcfg(t, tlen); break; /* "MCFG" */
		case 0x54445447: gtdt(t, tlen); break; /* "GTDT" */
		case 0x50434146: fadt(t, tlen); break; /* "FACP" */
		}
	}
}

static void gop(void)
{
	static EFI_GUID guid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
	EFI_HANDLE *h = NULL;
	UINTN n = 0;

	print("\n[gop]\n");
	if (EFI_ERROR(bs->LocateHandleBuffer(ByProtocol, &guid, NULL, &n, &h))) {
		print("none\n");
		return;
	}
	for (UINTN i = 0; i < n; i++) {
		EFI_GRAPHICS_OUTPUT_PROTOCOL *g;
		EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *m;

		if (EFI_ERROR(bs->HandleProtocol(h[i], &guid, (void **)&g)) || !g->Mode)
			continue;
		m = g->Mode;
		print("GOP %u mode %u of %u\n", U(i), U(m->Mode), U(m->MaxMode));
		if (!m->Info)
			continue;
		print("  %ux%u stride %u format %u\n",
		      U(m->Info->HorizontalResolution),
		      U(m->Info->VerticalResolution),
		      U(m->Info->PixelsPerScanLine), U(m->Info->PixelFormat));
		print("  framebuffer %x size %x\n", U(m->FrameBufferBase),
		      U(m->FrameBufferSize));
	}
	bs->FreePool(h);
}

static const char *mem_name(u32 type)
{
	static const char *const names[] = {
		"Reserved", "LoaderCode", "LoaderData", "BSCode", "BSData",
		"RTCode", "RTData", "Conventional", "Unusable", "ACPIReclaim",
		"ACPINVS", "MMIO", "MMIOPort", "PalCode", "Persistent",
	};

	return type < sizeof(names) / sizeof(names[0]) ? names[type] : "Other";
}

/* RAM that is free now, or after ExitBootServices() if `later`. */
static int usable(u32 type, int later)
{
	return type == EfiConventionalMemory ||
	       (later && type >= EfiLoaderCode && type <= EfiBootServicesData);
}

static void largest(const u8 *map, UINTN size, UINTN dsize, int later)
{
	u64 base = 0, end = 0, best = 0, best_len = 0, total = 0;

	for (UINTN o = 0; o + dsize <= size; o += dsize) {
		const EFI_MEMORY_DESCRIPTOR *d = (const void *)(map + o);
		u64 len = d->NumberOfPages << 12;

		if (!usable(d->Type, later))
			continue;
		total += len;
		if (d->PhysicalStart != end)
			base = d->PhysicalStart;
		end = d->PhysicalStart + len;
		if (end - base > best_len) {
			best = base;
			best_len = end - base;
		}
	}
	print("%s: total %u MiB, largest %x-%x %u MiB\n",
	      later ? "free after ExitBootServices" : "free now", total >> 20,
	      best, best + best_len, best_len >> 20);
}

static void memmap(void)
{
	UINTN size = 0, key, dsize = 0;
	UINT32 dver;
	u8 *map = NULL;
	u64 prev = 0;
	EFI_STATUS s;

	print("\n[memmap]\n");
	bs->GetMemoryMap(&size, NULL, &key, &dsize, &dver);
	/* The allocation below can itself add descriptors. */
	size += 16 * dsize;
	if (EFI_ERROR(bs->AllocatePool(EfiLoaderData, size, (void **)&map))) {
		print("no memory\n");
		return;
	}
	s = bs->GetMemoryMap(&size, (void *)map, &key, &dsize, &dver);
	if (EFI_ERROR(s)) {
		print("GetMemoryMap failed %x\n", U(s));
		return;
	}
	for (UINTN o = 0; o + dsize <= size; o += dsize) {
		const EFI_MEMORY_DESCRIPTOR *d = (const void *)(map + o);

		print("%x-%x %s attr %x\n", U(d->PhysicalStart),
		      U(d->PhysicalStart + (d->NumberOfPages << 12)),
		      mem_name(d->Type), U(d->Attribute));
		/* largest() merges neighbors, so it needs address order. */
		if (d->PhysicalStart < prev)
			print("WARNING: map is not sorted\n");
		prev = d->PhysicalStart;
	}
	print("descriptors %u\n", U(size / dsize));
	largest(map, size, dsize, 0);
	largest(map, size, dsize, 1);
	bs->FreePool(map);
}

/* Called by gnu-efi's crt0 after relocation. */
EFI_STATUS _entry(EFI_HANDLE image, EFI_SYSTEM_TABLE *systab)
{
	(void)image;
	st = systab;
	bs = st->BootServices;

	print("\n=== malum inventory begin ===\n");
	print("UEFI revision %x firmware revision %x\n", U(st->Hdr.Revision),
	      U(st->FirmwareRevision));
	cpu_regs();
	acpi();
	gop();
	memmap();
	print("=== malum inventory end ===\n");
	print("returning to the boot manager in 30 s\n");
	/* Time for the harness to power-cycle before Linux starts. */
	bs->Stall(30 * 1000 * 1000);
	return EFI_SUCCESS;
}
