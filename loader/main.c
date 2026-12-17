/* SPDX-License-Identifier: GPL-3.0-or-later */
/* MalumAmpere.efi: boots the Malum payload, or prints the board inventory if there is none. */
#include "loader.h"

EFI_SYSTEM_TABLE *st;
EFI_BOOT_SERVICES *bs;

/* Called by gnu-efi's crt0 after relocation. */
EFI_STATUS _entry(EFI_HANDLE image, EFI_SYSTEM_TABLE *systab)
{
	EFI_STATUS s;

	st = systab;
	bs = st->BootServices;

	s = boot_payload(image);
	if (s == EFI_NOT_FOUND)
		inventory();
	else
		print("malum loader failed: status %x\n", U(s));
	print("returning to the boot manager in 30 s\n");
	/* Time for the harness to power-cycle before Linux starts. */
	bs->Stall(30 * 1000 * 1000);
	return s == EFI_NOT_FOUND ? EFI_SUCCESS : s;
}
