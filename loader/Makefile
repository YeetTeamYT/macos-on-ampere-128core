# SPDX-License-Identifier: GPL-3.0-or-later
# Native arm64 build; links only gnu-efi's crt0 and reloc (see LICENSING.md).
GNUEFI_INC ?= /usr/include/efi
GNUEFI_LIB ?= /usr/lib
OUT ?= build

CFLAGS = -std=gnu11 -O2 -Wall -Wextra -Werror -ffreestanding -fshort-wchar \
	-fpic -fvisibility=hidden -fno-stack-protector -fno-asynchronous-unwind-tables \
	-fno-tree-loop-distribute-patterns -mgeneral-regs-only -mstrict-align
LDFLAGS = -nostdlib -shared -Bsymbolic --no-undefined -znocombreloc -T $(GNUEFI_LIB)/elf_aarch64_efi.lds
SECTIONS = .text .sdata .data .dynamic .rodata .rel .rela .rel.* .rela.* .reloc

$(OUT)/MalumAmpere.efi: $(OUT)/MalumAmpere.so
	objcopy $(addprefix -j ,$(SECTIONS)) -O efi-app-aarch64 $< $@

$(OUT)/MalumAmpere.so: $(OUT)/main.o
	$(LD) $(LDFLAGS) $(GNUEFI_LIB)/crt0-efi-aarch64.o $< -o $@ -L $(GNUEFI_LIB) -lgnuefi

$(OUT)/main.o: main.c Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -isystem $(GNUEFI_INC) -isystem $(GNUEFI_INC)/aarch64 -c $< -o $@

clean:
	rm -rf $(OUT)

.PHONY: clean
