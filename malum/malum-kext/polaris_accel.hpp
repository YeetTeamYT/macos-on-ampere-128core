// SPDX-License-Identifier: MIT
#pragma once
/* PectinPolarisAccelerator: the kernel side of Metal compute on an AMD Polaris
 * (GFX8) card behind PCIe1.
 *
 * pectin-amdgpu gfx-init (root, user space) loads the GPU firmware and starts
 * the GFX ring in VRAM, then hands the ring to this service. From then on any
 * process can open PectinPolarisUserClient, map the VRAM aperture and submit
 * indirect buffers (IBs) it wrote there. The kernel owns the ring and the
 * register BAR: apps never map registers. Bus mastering stays off, so the GPU
 * can reach only its own VRAM, but any client can still hang the GPU.
 *
 * externalMethod selectors (scalars only):
 *   0 INFO:    out[0] ring ready, [1] VRAM aperture bytes, [2] VRAM MiB,
 *              [3] MC address of aperture offset 0, [4] client area offset,
 *              [5] client area bytes, [6] last fence value
 *   1 SUBMIT:  in[0] IB MC address, in[1] IB dwords -> out[0] fence value
 *   2 WAIT:    in[0] fence value, in[1] timeout in microseconds -> out[0] last fence
 *              (kIOReturnTimeout when not reached). Invalidates the HDP read
 *              cache, so CPU reads of VRAM afterwards see what the GPU wrote.
 *   3 HANDOFF: root only. in[0] ring aperture offset, [1] ring dwords (power of
 *              two), [2] current write pointer, [3] fence aperture offset,
 *              [4] last fence value, [5] MC address of aperture offset 0,
 *              [6] client area offset, [7] client area bytes
 *   4 ALLOC:   in[0] bytes, optional in[1] flags -> out[0] VRAM offset of a
 *              block (64 KiB granules), the client's until FREE or it closes.
 *              Without flags the block is in the client area (CPU-visible
 *              through the aperture); flag 1 puts it in the VRAM above the
 *              aperture, up to 16 MiB below the top: GPU-only memory. Flag 2 puts it in the HOST window
 *              instead: offset 1<<48 + x is window offset x
 *   5 FREE:    in[0] offset ALLOC returned
 *   6 IDS:     out[0] PCI device, [1] revision, [2] subsystem vendor, [3] subsystem, [4] ROM copy bytes,
 *              [5] register BAR bytes, [6] VRAM aperture bytes (the Astra: pectin-amdgpu's macOS backend)
 *   7 MIRROR:  root only. in[0] aperture offset of a linear XRGB8888 surface the card scans out, [1] width,
 *              [2] height, [3] bytes per row: the Astra's display copies its frames there too. Width 0 stops it
 *   8 HOST:    out[0] physical (and bus) address of host RAM the GPU may reach, [1] its size; 0 when there is none
 * A new HANDOFF forgets all allocations.
 * clientMemoryForType(0): the VRAM aperture, write-combined; (1) the register BAR, uncached, root only;
 * (2) the kext's copy of the option ROM; (3) the HOST window, cached (the GPU's DMA is coherent).
 *
 * On the Astra the kext lists the card (gpu_pci_altra.cpp) and pectin-amdgpu, as root, posts it and loads its
 * firmware through types 1 and 2 before the handoff. The service is an IOAccelerator, never an IOGPU, and its Metal
 * device (PectinPolaris) is headless, so WindowServer keeps Malum's own device and the VGA output.
 */

#include "vma2_kpi.hpp"

namespace pectin::pci::polaris {

using ravyn::IOMemoryDescriptor;
using ravyn::IOService;

// Publishes the accelerator under `nub` (the GPU's PCI nub). `vramCpu` and
// `regsCpu` are CPU physical addresses of the VRAM aperture and register BAR;
// device and revision are the GPU's PCI IDs (they pick the model name).
// `rom` is a copy of the option ROM, which the accelerator keeps. vramMiB may be 0 for a card not posted yet: the
// handoff reads it again.
void publish(IOService *nub, uint64_t vramCpu, uint64_t vramBytes, uint64_t regsCpu, uint32_t regsBytes,
             uint32_t vramMiB, uint16_t device, uint8_t revision, uint32_t subsystem, IOMemoryDescriptor *rom,
             uint32_t romBytes, uint64_t hostPa, uint64_t hostBytes) noexcept;

// CRTC0's hardware cursor, for when the kext does not copy the screen to the card: the w x h premultiplied BGRA
// pixels at px (stride bytes per row, up to 128 x 128) with their top-left at x, y; px nullptr hides it. ctx is the
// accelerator, as mirror()'s.
void hw_cursor(void *ctx, const uint8_t *px, uint32_t stride, uint32_t w, uint32_t h, int32_t x, int32_t y) noexcept;
// Show the renderer's scanout buffer SLOT (0 or 1) on CRTC0 from the next vertical blank.
void flip(void *ctx, uint32_t slot) noexcept;

} // namespace pectin::pci::polaris

namespace altra::display {
// Also copies the Astra's screen to `width` x `height` pixels at CPU physical address `phys`, `pitch` bytes per row
// (graphics_altra.cpp), calling flush(ctx) after each pass that wrote something; phys 0 stops. False when the copy
// cannot be set up.
bool mirror(uint64_t phys, uint32_t width, uint32_t height, uint32_t pitch, void (*flush)(void *),
            void *ctx) noexcept;
// The cursor WindowServer shows (iomfb_pi5.cpp, Altra build), for the card's own cursor when the copy is off.
void cursor(const uint8_t *px, uint32_t stride, uint32_t w, uint32_t h, int32_t x, int32_t y) noexcept;
// True after the copy went off until cursor() runs: WindowServer sends a cursor only when it changes.
bool cursor_stale() noexcept;
// With the copy off: show the scanout buffer of the framebuffer just swapped in (its MalumScanoutSlot tag).
void flip(uint32_t slot) noexcept;
} // namespace altra::display
