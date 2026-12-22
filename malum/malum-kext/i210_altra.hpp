// SPDX-License-Identifier: MIT
#pragma once
/* The Astra's I210 as device 00:02.0 on the emulated PCI bridge in usb_altra.cpp, for Apple's AppleEthernetE1000.dext. */

#include <stdint.h>

namespace ravyn::i210_altra {

constexpr uint32_t kBdf = 2u << 3; /* as (space >> 8) & 0xFFFF */
uint32_t read_dword(uint32_t reg);
void write(uint32_t reg, uint32_t width, uint32_t value);

} // namespace ravyn::i210_altra
