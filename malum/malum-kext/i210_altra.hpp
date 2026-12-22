// SPDX-License-Identifier: MIT
#pragma once
/* The Astra's I210, for the two ways to drive it: our driver (eth_i210_altra.cpp), and Apple's AppleEthernetE1000.dext,
 * for which i210_pci_altra.cpp lists the card as device 00:02.0 on the emulated bridge in usb_altra.cpp. */

#include <stdint.h>
#include "malum_platform.hpp"

namespace ravyn::i210_altra {

/* Checks the card from machines/NAME.conf and readies it and the bridges above it for DMA; maps its config space. */
bool prepare_card(MmioRegion *cfg, uint64_t *bar);
/* whether the payload was packed with --apple-i210 */
bool for_apple();

constexpr uint32_t kBdf = 2u << 3; /* as (space >> 8) & 0xFFFF */
uint32_t read_dword(uint32_t reg);
void write(uint32_t reg, uint32_t width, uint32_t value);

} // namespace ravyn::i210_altra
