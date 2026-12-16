# MalumAmpere.efi

UEFI loader for Malum on the Altra. See [../docs/BOOT-FLOW.md](../docs/BOOT-FLOW.md).

Built natively on Linux on the Astra with [gnu-efi](https://github.com/ncroxon/gnu-efi). From astra-jump:

```bash
harness/astra-build   # writes build/efi/MalumAmpere.efi
```

It prints the board inventory on the UEFI console, waits 30 s, then returns to the boot manager. It loads nothing yet (M2).
