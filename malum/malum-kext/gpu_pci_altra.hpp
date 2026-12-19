// SPDX-License-Identifier: MIT
#pragma once
/* The PCIe GPU as device 00:01.0 on the emulated bridge in usb_altra.cpp: listed, not yet driven. */

#include <stdint.h>

namespace ravyn::gpu_pci {

constexpr uint32_t kBdf = 1u << 3; /* bus 0, device 1, function 0, as (space >> 8) & 0xFFFF */

/* the config dword at reg (0x000-0xFFF), or all-ones if there is no GPU */
uint32_t read_dword(uint32_t reg);
/* a write of width bytes (value in the low bytes) at reg, which may be unaligned within its dword */
void write(uint32_t reg, uint32_t width, uint32_t value);

} // namespace ravyn::gpu_pci
