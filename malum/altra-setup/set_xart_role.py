#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""set_xart_role.py PARTITION: give the role-less xART volume in an unmounted iSC container its role.

macOS's own call for this needs an Apple entitlement, so edit the volume superblocks instead. The idea is
pectin's (MIT); the offsets are from the Apple File System Reference (apfs_superblock_t, obj_phys_t).
"""
import struct
import sys

BLOCK = 4096
XART = 0x100  # APFS_VOL_ROLE_XART
ROLE_OFF, NAME_OFF = 0x3C4, 0x2C0


def checksum(block: bytes) -> bytes:
    """Fletcher-64 over everything after the 8-byte checksum field."""
    mod, lo, hi = 0xFFFFFFFF, 0, 0
    for (word,) in struct.iter_unpack("<I", block[8:]):
        lo = (lo + word) % mod
        hi = (hi + lo) % mod
    first = mod - (lo + hi) % mod
    return struct.pack("<2I", first, mod - (lo + first) % mod)


def patch(image: bytearray) -> int:
    """Set the role in every copy of the xART superblock. Raises without changes if one looks wrong."""
    if image[32:36] != b"NXSB" or struct.unpack_from("<I", image, 36)[0] != BLOCK:
        raise ValueError("not an APFS container with 4 KiB blocks")
    found = []
    for off in range(0, len(image) - BLOCK + 1, BLOCK):
        if image[off + 32:off + 36] != b"APSB" or image[off + NAME_OFF:off + NAME_OFF + 5] != b"xART\0":
            continue
        block = image[off:off + BLOCK]
        role, = struct.unpack_from("<H", block, ROLE_OFF)
        if checksum(block) != block[:8] or role not in (0, XART):
            raise ValueError(f"unexpected xART superblock at {off:#x}")
        found.append(off)
    if not found:
        raise ValueError("no xART volume")
    for off in found:
        struct.pack_into("<H", image, off + ROLE_OFF, XART)
        image[off:off + 8] = checksum(image[off:off + BLOCK])
    return len(found)


def main() -> None:
    with open(sys.argv[1], "r+b") as f:
        old = f.read()
        image = bytearray(old)
        count = patch(image)
        for off in range(0, len(image), BLOCK):
            if image[off:off + BLOCK] != old[off:off + BLOCK]:
                f.seek(off)
                f.write(image[off:off + BLOCK])
    print(f"xART role set in {count} superblocks")


if __name__ == "__main__":
    main()
