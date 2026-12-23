/* SPDX-License-Identifier: MIT */
/* Boot payload and EL2 handoff formats for boards started by a UEFI loader (TARGET_ALTRA).
 * Written by pack_altra.py; the loader reads the payload and the EL2 stub reads the handoff.
 * Little-endian, naturally aligned, addresses are physical. */
#ifndef MALUM_HANDOFF_H
#define MALUM_HANDOFF_H

#include <stdint.h>

#define MALUM_PAYLOAD_MAGIC 0x444c59504d4c414dULL /* "MALMPYLD" */
#define MALUM_HANDOFF_MAGIC 0x46444e484d4c414dULL /* "MALMHNDF" */
#define MALUM_FORMAT_VERSION 6u
#define MALUM_MAX_SEGMENTS 8u

struct malum_segment {
    uint64_t file_offset;
    uint64_t pa;
    uint64_t size;
};

/* At offset 0 of the payload file. The loader must refuse to boot if any board_* value differs
 * from what the firmware or CPU reports: the DeviceTree in the payload is built from them. */
struct malum_payload {
    uint64_t magic;
    uint32_t version;
    uint32_t segment_count;
    uint64_t region_pa; /* RAM to reserve: all segments plus the memory given to XNU */
    uint64_t region_size;
    uint64_t clean_size; /* bytes from region_pa to clean to the point of coherency */
    uint64_t stub_pa;    /* entered at EL2 with the MMU off and x0 = handoff_pa */
    uint64_t handoff_pa;
    uint64_t board_uart_pa;
    uint64_t board_gicd_pa;
    uint64_t board_gicr_pa; /* first redistributor frame */
    uint64_t board_gicr_size;
    uint64_t board_boot_frame; /* index of the boot CPU's redistributor */
    uint64_t board_mpidr;   /* boot CPU, affinity bits only */
    uint64_t board_cntfrq_hz;
    uint64_t video_pa; /* struct malum_video for the loader to fill in if UEFI has a screen */
    uint64_t gpu_dma_pa; /* RAM the PCIe GPU may write, which must be free when UEFI exits; size 0: none */
    uint64_t gpu_dma_size;
    uint64_t gpu_vram_pa; /* the PCIe GPU's memory: a screen in it is the card's; size 0: no GPU */
    uint64_t gpu_vram_size;
    struct malum_segment segments[MALUM_MAX_SEGMENTS];
};

/* XNU's boot_args.Video */
struct malum_video {
    uint64_t base;
    uint64_t display;
    uint64_t row_bytes;
    uint64_t width;
    uint64_t height;
    uint64_t depth;
};

struct malum_handoff {
    uint64_t magic;
    uint32_t version;
    uint32_t reserved;
    uint64_t uart_pa; /* PL011, already configured by firmware */
    uint64_t kernel_entry_pa;
    uint64_t boot_args_pa;
    uint64_t gicd_pa;
    uint64_t gicr_pa; /* first redistributor frame */
    uint64_t gicr_size;
};

_Static_assert(sizeof(struct malum_payload) == 344, "payload header layout");
_Static_assert(sizeof(struct malum_handoff) == 64, "handoff layout");

#endif
