// SPDX-License-Identifier: MIT
#pragma once
// graphics_altra.cpp's side of the RX 460's screen, for Windfall's accelerator (hosts/malum glue) and iomfb_pi5.cpp.

#include <stdint.h>
struct wf_display;

namespace altra::display {
// Also copies the Astra's screen to `width` x `height` pixels at CPU physical address `phys`, `pitch` bytes per row,
// calling flush(ctx) after each pass that wrote something; phys 0 stops. False when the copy cannot be set up.
bool mirror(uint64_t phys, uint32_t width, uint32_t height, uint32_t pitch, void (*flush)(void *),
            void *ctx) noexcept;
// The cursor WindowServer shows (iomfb_pi5.cpp, Altra build), for the card's own cursor when the copy is off.
void cursor(const uint8_t *px, uint32_t stride, uint32_t w, uint32_t h, int32_t x, int32_t y) noexcept;
// True after the copy went off until cursor() runs: WindowServer sends a cursor only when it changes.
bool cursor_stale() noexcept;
// With the copy off: show the scanout buffer of the framebuffer just swapped in (its MalumScanoutSlot tag).
void flip(uint32_t slot) noexcept;
// Windfall's DISPLAY: the modes of a monitor connected to the card, macOS's pick with the size of its frames, and that the card shows it.
void modes(const wf_display &d) noexcept;
uint32_t wanted(uint32_t &index, uint32_t &w, uint32_t &h) noexcept;
void shown() noexcept;
} // namespace altra::display
