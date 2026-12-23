/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Loads the payload packed by Malum's pack_altra.py and enters its EL2 stub.
 * Table offsets: ACPI 6.5 (MADT), Microsoft SPCR specification.
 * GICR_TYPER layout: Arm GIC architecture specification (IHI 0069).
 */
#include "loader.h"
#include "malum_handoff.h"

#define PAGE 4096
#define GICR_TYPER 0x8
#define GICR_FRAME_SIZE 0x20000ULL
#define MPIDR_AFFINITY 0xff00ffffffULL

extern void enter_stub(u64 stub, u64 handoff) __attribute__((noreturn));
__asm__(
	".text\n"
	".global enter_stub\n"
	"enter_stub:\n"
	"	msr	daifset, #0xf\n"
	"	mov	x4, x0\n"
	"	mrs	x2, sctlr_el2\n"
	"	bic	x2, x2, #(1 << 0)\n"	/* M */
	"	bic	x2, x2, #(1 << 2)\n"	/* C */
	"	msr	sctlr_el2, x2\n"
	"	isb\n"
	"	tlbi	alle2\n"
	"	ic	iallu\n"
	"	dsb	sy\n"
	"	isb\n"
	"	mov	x0, x1\n"
	"	br	x4\n");

static int check(const char *what, u64 board, u64 payload)
{
	if (board == payload)
		return 1;
	print("%s: board has %x, payload expects %x\n", what, board, payload);
	return 0;
}

/* The payload's DeviceTree hard-codes these, so a mismatch must stop the boot. */
static int board_matches(const struct malum_payload *p)
{
	const u8 *spcr = find_acpi("SPCR"), *madt = find_acpi("APIC");
	u64 mpidr = sysreg(MPIDR_EL1) & MPIDR_AFFINITY;
	u64 gicd = 0, gicr = 0, gicr_len = 0, typer, affinity;
	int ok = 1;

	if (!spcr || !madt) {
		print("SPCR or MADT missing\n");
		return 0;
	}
	for (u32 o = 44; o + 2 <= rd32(madt, 4);) {
		const u8 *e = madt + o;

		if (rd8(e, 0) == 0x0c)
			gicd = rd64(e, 8);
		if (rd8(e, 0) == 0x0e) {
			gicr = rd64(e, 4);
			gicr_len = rd32(e, 12);
		}
		if (rd8(e, 1) < 2)
			break;
		o += rd8(e, 1);
	}
	ok &= check("EL", sysreg(CurrentEL) >> 2 & 3, 2);
	ok &= check("UART", rd64(spcr, 44), p->board_uart_pa);
	ok &= check("GICD", gicd, p->board_gicd_pa);
	ok &= check("MPIDR", mpidr, p->board_mpidr);
	ok &= check("CNTFRQ", sysreg(CNTFRQ_EL0), p->board_cntfrq_hz);
	ok &= check("GICR", gicr, p->board_gicr_pa);
	ok &= check("GICR size", gicr_len, p->board_gicr_size);
	if (!ok || p->board_boot_frame >= gicr_len / GICR_FRAME_SIZE)
		return 0;
	typer = *(volatile u64 *)(gicr + p->board_boot_frame * GICR_FRAME_SIZE + GICR_TYPER);
	/* TYPER[63:32] is Aff3..Aff0; MPIDR keeps Aff3 in bits 39:32. */
	affinity = (typer >> 32 & 0xffffff) | (typer >> 56) << 32;
	ok &= check("GICR affinity", affinity, mpidr);
	return ok;
}

static EFI_STATUS open_payload(EFI_HANDLE image, EFI_LOADED_IMAGE **li,
			       EFI_FILE_PROTOCOL **file)
{
	static EFI_GUID li_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
	static EFI_GUID fs_guid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
	static CHAR16 path[] = L"\\EFI\\malum\\payload.bin";
	EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs;
	EFI_FILE_PROTOCOL *root;
	EFI_STATUS s;

	s = bs->HandleProtocol(image, &li_guid, (void **)li);
	if (EFI_ERROR(s))
		return s;
	s = bs->HandleProtocol((*li)->DeviceHandle, &fs_guid, (void **)&fs);
	if (EFI_ERROR(s))
		return s;
	s = fs->OpenVolume(fs, &root);
	if (EFI_ERROR(s))
		return s;
	s = root->Open(root, file, path, EFI_FILE_MODE_READ, 0);
	root->Close(root);
	return s;
}

static EFI_STATUS read_at(EFI_FILE_PROTOCOL *f, u64 off, void *buf, u64 size)
{
	UINTN n = size;
	EFI_STATUS s = f->SetPosition(f, off);

	if (EFI_ERROR(s))
		return s;
	s = f->Read(f, &n, buf);
	if (EFI_ERROR(s))
		return s;
	return n == size ? EFI_SUCCESS : EFI_END_OF_FILE;
}

/* Is [pa, pa + size) inside [base, base + len)? */
static int inside(u64 pa, u64 size, u64 base, u64 len)
{
	return pa >= base && size <= len && pa - base <= len - size;
}

static int header_ok(const struct malum_payload *p)
{
	u64 base = p->region_pa, len = p->region_size;

	if (p->magic != MALUM_PAYLOAD_MAGIC || p->version != MALUM_FORMAT_VERSION ||
	    !p->segment_count || p->segment_count > MALUM_MAX_SEGMENTS)
		return 0;
	if ((base | len) % PAGE || !len || base + len < base || p->clean_size % PAGE || p->clean_size > len)
		return 0;
	if ((p->gpu_dma_pa | p->gpu_dma_size) % PAGE || p->gpu_dma_pa + p->gpu_dma_size < p->gpu_dma_pa)
		return 0;
	for (u32 i = 0; i < p->segment_count; i++)
		if (!inside(p->segments[i].pa, p->segments[i].size, base, p->clean_size))
			return 0;
	return inside(p->stub_pa, 4, base, p->clean_size) &&
	       inside(p->handoff_pa, sizeof(struct malum_handoff), base, p->clean_size) &&
	       inside(p->video_pa, sizeof(struct malum_video), base, p->clean_size);
}

/* With several screens UEFI may leave this one at 800x600: 1920x1080 if it has that and is smaller now. */
static void full_hd(EFI_GRAPHICS_OUTPUT_PROTOCOL *g)
{
	if (g->Mode->Info->HorizontalResolution >= 1920)
		return;
	for (UINT32 i = 0; i < g->Mode->MaxMode; i++) {
		EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *m;
		UINTN size;
		int fits;

		if (EFI_ERROR(g->QueryMode(g, i, &size, &m)))
			continue;
		fits = m->HorizontalResolution == 1920 && m->VerticalResolution == 1080 &&
		       m->PixelFormat == PixelBlueGreenRedReserved8BitPerColor;
		bs->FreePool(m);
		if (fits) {
			if (EFI_ERROR(g->SetMode(g, i)))
				print("cannot set 1920x1080\n");
			return;
		}
	}
}

/* Gives XNU a screen UEFI draws on, the first one outside the GPU's memory if there is one: macOS starts the card itself,
 * which can stop UEFI's picture. XNU's text console writes 32-bit xRGB, which is UEFI's BGRx.
 * display 0 is text mode; with 1, XNU waits for a progress screen and draws no text. */
static void set_video(struct malum_video *v, u64 vram, u64 vram_size)
{
	static EFI_GUID guid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
	const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *m;
	EFI_GRAPHICS_OUTPUT_PROTOCOL *g, *use = NULL;
	EFI_HANDLE *h = NULL;
	UINTN n = 0;

	if (EFI_ERROR(bs->LocateHandleBuffer(ByProtocol, &guid, NULL, &n, &h)))
		n = 0;
	for (UINTN i = 0; i < n; i++) {
		int on_gpu;

		if (EFI_ERROR(bs->HandleProtocol(h[i], &guid, (void **)&g)) || !g->Mode || !g->Mode->Info ||
		    !g->Mode->FrameBufferBase || g->Mode->Info->PixelFormat != PixelBlueGreenRedReserved8BitPerColor)
			continue;
		on_gpu = inside(g->Mode->FrameBufferBase, 0, vram, vram_size);
		print("screen %u at %x%s\n", (u64)i, g->Mode->FrameBufferBase, on_gpu ? " (the GPU's)" : "");
		if (!use || !on_gpu)
			use = g;
		if (!on_gpu)
			break;
	}
	if (h)
		bs->FreePool(h);
	if (!use) {
		print("no usable screen\n");
		return;
	}
	full_hd(use);
	m = use->Mode->Info;
	*v = (struct malum_video){ use->Mode->FrameBufferBase, 0, m->PixelsPerScanLine * 4ULL,
				   m->HorizontalResolution, m->VerticalResolution, 32 };
	print("screen %ux%u at %x\n", v->width, v->height, v->base);
}

/* The stub and XNU start with the MMU off, so they bypass the caches. */
static void clean_to_poc(u64 base, u64 size)
{
	u64 step = 4ULL << (sysreg(CTR_EL0) >> 16 & 0xf);

	for (u64 a = base & ~(step - 1); a < base + size; a += step)
		__asm__ volatile("dc civac, %0" :: "r"(a));
	__asm__ volatile("dsb sy");
}

/* Will all of [base, base + len) be free once boot services are gone? Descriptors don't overlap. */
static int free_after_exit(const u8 *map, u64 size, u64 dsize, u64 base, u64 len)
{
	u64 found = 0;

	for (u64 off = 0; off + dsize <= size; off += dsize) {
		const EFI_MEMORY_DESCRIPTOR *d = (const void *)(map + off);
		u64 start = d->PhysicalStart, end = start + d->NumberOfPages * PAGE;

		if (!ram_usable(d->Type, 1))
			continue;
		start = start > base ? start : base;
		end = end < base + len ? end : base + len;
		if (start < end)
			found += end - start;
	}
	return found == len;
}

/* EFI_NOT_FOUND: the region is not all free RAM; EFI_NO_MAPPING: the GPU's DMA window is not. */
static EFI_STATUS exit_boot_services(EFI_HANDLE image, u64 base, u64 len, u64 dma, u64 dma_len)
{
	static u8 map[64 * 1024] __attribute__((aligned(16)));
	EFI_STATUS s = EFI_ABORTED;

	/* The first call can change the map and invalidate the key; UEFI 2.10 7.4.6 allows a retry. */
	for (int i = 0; i < 2 && EFI_ERROR(s); i++) {
		UINTN size = sizeof(map), key, dsize;
		UINT32 dver;

		s = bs->GetMemoryMap(&size, (void *)map, &key, &dsize, &dver);
		if (EFI_ERROR(s))
			return s;
		if (!free_after_exit(map, size, dsize, base, len))
			return EFI_NOT_FOUND;
		if (dma_len && !free_after_exit(map, size, dsize, dma, dma_len))
			return EFI_NO_MAPPING;
		s = bs->ExitBootServices(image, key);
	}
	return s;
}

EFI_STATUS boot_payload(EFI_HANDLE image)
{
	static struct malum_payload p;
	EFI_PHYSICAL_ADDRESS region;
	EFI_LOADED_IMAGE *li;
	EFI_FILE_PROTOCOL *f;
	EFI_STATUS s;

	s = open_payload(image, &li, &f);
	if (EFI_ERROR(s))
		return s;

	print("\n=== malum loader ===\n");
	s = read_at(f, 0, &p, sizeof(p));
	if (EFI_ERROR(s))
		goto close;
	if (!header_ok(&p)) {
		print("bad payload header\n");
		s = EFI_LOAD_ERROR;
		goto close;
	}
	if (!board_matches(&p)) {
		s = EFI_UNSUPPORTED;
		goto close;
	}
	print("board matches the payload\n");

	region = p.region_pa;
	/* UEFI may still use the rest; exit_boot_services() checks that it becomes free. */
	s = bs->AllocatePages(AllocateAddress, EfiLoaderData, p.clean_size / PAGE, &region);
	if (EFI_ERROR(s)) {
		print("cannot reserve %x +%x\n", p.region_pa, p.clean_size);
		goto close;
	}
	for (u32 i = 0; i < p.segment_count; i++) {
		const struct malum_segment *g = &p.segments[i];

		print("segment %x +%x\n", g->pa, g->size);
		s = read_at(f, g->file_offset, (void *)g->pa, g->size);
		if (EFI_ERROR(s)) {
			bs->FreePages(region, p.clean_size / PAGE);
			goto close;
		}
	}
	f->Close(f);
	set_video((void *)p.video_pa, p.gpu_vram_pa, p.gpu_vram_size);

	print("HCR_EL2 %x SCTLR_EL2 %x\n", sysreg(HCR_EL2), sysreg(SCTLR_EL2));
	print("leaving UEFI, stub %x handoff %x\n", p.stub_pa, p.handoff_pa);
	s = exit_boot_services(image, p.region_pa, p.region_size, p.gpu_dma_pa, p.gpu_dma_size);
	if (EFI_ERROR(s)) {
		if (s == EFI_NOT_FOUND)
			print("%x +%x is not all free RAM\n", p.region_pa, p.region_size);
		if (s == EFI_NO_MAPPING)
			print("GPU DMA window %x +%x is not all free RAM\n", p.gpu_dma_pa, p.gpu_dma_size);
		return s;
	}

	__asm__ volatile("msr daifset, #0xf");
	clean_to_poc(p.region_pa, p.clean_size);
	clean_to_poc((u64)li->ImageBase, li->ImageSize);
	enter_stub(p.stub_pa, p.handoff_pa);

close:
	f->Close(f);
	return s;
}
