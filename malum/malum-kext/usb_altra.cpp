// SPDX-License-Identifier: MIT
/* Gives Apple's AppleUSBXHCIPCI the Astra's USB controller (ASMedia ASM3042, 0003:04:00.0).
 *
 * The method is Malum's docs/APPLE-USB-STACK.md: AppleVirtualPlatformPCIE runs as the PCI bridge with its config
 * accessors redirected here, so macOS sees one PCI function. This controller is cache-coherent, reaches all RAM and
 * has a wired interrupt, so Malum's DMA and cache hooks are not needed.
 * pack_altra.py adds the /arm-io/pcie node; without it none of this code runs. */

#include "malum_platform.hpp"
#include "vma2_kpi.hpp"

extern "C" ravyn::IOReturn kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(
    void *resolver, void *nub, uint32_t *vectors, uint32_t count);

using namespace ravyn;

namespace {

/* MCFG and IORT, docs/HARDWARE.md: segment 3. */
constexpr uint64_t kEcamBase = 0x27FFF0000000ULL;
constexpr uint64_t kSmmuBase = 0x27FFE0000000ULL;
constexpr uint32_t kDeviceCfg = 4u << 20; /* 04:00.0 */
constexpr uint32_t kDeviceId = 0x30421B21u;
constexpr uint64_t kBarPa = 0x11300000ULL; /* where firmware puts it; pack_altra.py maps this address */
constexpr uint32_t kBarMask = 0xFFF00000u; /* claims 1 MiB, the whole bridge window, so it can't be moved */

/* INTA of every segment 3 root port, from the ACPI routing as Linux reports it (GIC hwirq 148). */
constexpr uint32_t kIntId = 148u;
constexpr uint64_t kGicdPa = 0x100100000000ULL;
constexpr uint32_t kGicdIrouter = 0x6000u;
constexpr uint64_t kBootCpuAffinity = 0x120000ULL; /* MPIDR, as BOOT_MPIDR in pack_altra.py */

/* AppleVirtualPlatformPCIEMSIController panics unless MSI_TYPER has bit 31. The function below has no MSI
 * capability, so the vectors are never used. */
constexpr uint32_t kMsiTyper = 0x80000000u | (1000u << 16) | 8u;

uint32_t g_cfg[16] = {
    kDeviceId, 0u, 0x0C033000u, 0u, static_cast<uint32_t>(kBarPa), 0u, 0u, 0u,
    0u, 0u, 0u, 0x21421B21u, 0u, 0u, 0u, 0x00000100u, /* INTA */
};
constexpr uint32_t kSbrnDword = 0x60u / 4u; /* serial bus release 3.0, default frame length */
MmioRegion g_xhci;
uint32_t g_op, g_rt;

uint32_t cfg_read_dword(uint32_t space, uint32_t reg) {
    if (((space >> 8) & 0xFFFFu) != 0u) return 0xFFFFFFFFu; /* only 00:00.0 exists */
    if (reg / 4u < 16u) return g_cfg[reg / 4u];
    return reg / 4u == kSbrnDword ? 0x2030u : 0u;
}

uint32_t cfg_reg(uint32_t space, uint32_t offset) {
    return ((space >> 16) & 0xF00u) | (offset & 0xFFu);
}

uint32_t cfg_read(uint32_t space, uint32_t offset, uint32_t width) {
    const uint32_t reg = cfg_reg(space, offset);
    const uint32_t value = cfg_read_dword(space, reg) >> (8u * (reg & 3u));
    return width == 4u ? value : value & ((1u << (8u * width)) - 1u);
}

void cfg_write(uint32_t space, uint32_t offset, uint32_t width, uint32_t value) {
    const uint32_t reg = cfg_reg(space, offset);
    if (((space >> 8) & 0xFFFFu) != 0u) return;
    uint32_t writable = reg / 4u == 1u ? 0x0546u : reg / 4u == 4u ? kBarMask : reg / 4u == 15u ? 0xFFu : 0u;
    const uint32_t shift = 8u * (reg & 3u);
    writable &= (width == 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u) << shift;
    if (writable == 0u) return;
    uint32_t &word = g_cfg[reg / 4u];
    word = (word & ~writable) | ((value << shift) & writable);
}

/* Apple's driver logs little, so print the controller's state once devices have had time to appear. */
void log_state(void *) {
    MmioRegion gicd{};
    if (!gicd.map(kGicdPa, 0x10000u)) return;
    const uint32_t bit = 1u << (kIntId % 32u), word = kIntId / 32u * 4u;
    for (uint32_t i = 0; i < 4u; ++i) {
        kpi_IOSleep(i == 0u ? 2000u : 8000u);
        klog("[ALTRA-USB] cmd %#x sts %#x iman %#x ports %#x %#x %#x %#x\n", g_xhci.rd32(g_op), g_xhci.rd32(g_op + 4u),
             g_xhci.rd32(g_rt + 0x20u), g_xhci.rd32(g_op + 0x400u), g_xhci.rd32(g_op + 0x410u),
             g_xhci.rd32(g_op + 0x420u), g_xhci.rd32(g_op + 0x430u));
        klog("[ALTRA-USB] INTID %u group %d enabled %d pending %d active %d\n", kIntId,
             (gicd.rd32(0x80u + word) & bit) != 0u, (gicd.rd32(0x100u + word) & bit) != 0u,
             (gicd.rd32(0x200u + word) & bit) != 0u, (gicd.rd32(0x300u + word) & bit) != 0u);
    }
}

bool bring_up() {
    MmioRegion smmu{}, cfg{}, gicd{};
    if (!smmu.map(kSmmuBase, 0x1000u) || !cfg.map(kEcamBase + kDeviceCfg, 0x1000u) || !gicd.map(kGicdPa, 0x10000u))
        return false;
    const uint32_t cr0 = smmu.rd32(0x20u), gbpa = smmu.rd32(0x44u);
    const uint32_t id = cfg.rd32(0u), bar = cfg.rd32(0x10u);
    klog("[ALTRA-USB] id %#x BAR0 %#x:%#x SMMU CR0 %#x GBPA %#x\n", id, cfg.rd32(0x14u), bar, cr0, gbpa);
    if ((cr0 & 1u) != 0u || (gbpa & (1u << 20)) != 0u) return false; /* DMA would be translated or blocked */
    if (id != kDeviceId || (bar & ~0xFu) != kBarPa || cfg.rd32(0x14u) != 0u) return false;
    /* Memory space and bus master on, INTx not disabled. The upper half is write-1-to-clear status. */
    cfg.wr32(0x04u, 0x0006u);

    if (!g_xhci.map(kBarPa, 0x8000u)) return false;
    g_op = g_xhci.rd32(0u) & 0xFFu;
    g_rt = g_xhci.rd32(0x18u) & ~0x1Fu;
    /* AppleUSBXHCI can't halt a controller it did not start, so stop and reset it first. */
    g_xhci.wr32(g_op, g_xhci.rd32(g_op) & ~1u);
    for (uint32_t i = 0; i < 20u && (g_xhci.rd32(g_op + 4u) & 1u) == 0u; ++i)
        kpi_IOSleep(1u);
    g_xhci.wr32(g_op, 2u);
    uint32_t ms = 0;
    while (ms < 1000u && ((g_xhci.rd32(g_op) & 2u) != 0u || (g_xhci.rd32(g_op + 4u) & (1u << 11)) != 0u)) {
        kpi_IOSleep(1u);
        ++ms;
    }
    klog("[ALTRA-USB] xHCI %#x reset in %u ms, status %#x\n", g_xhci.rd32(0u) >> 16, ms, g_xhci.rd32(g_op + 4u));
    /* XNU never writes the routing registers, and its CPU numbers aren't the ones the GIC knows. */
    gicd.wr32(kGicdIrouter + 8u * kIntId + 4u, static_cast<uint32_t>(kBootCpuAffinity >> 32));
    gicd.wr32(kGicdIrouter + 8u * kIntId, static_cast<uint32_t>(kBootCpuAffinity));
    kpi_IOCreateThread(log_state, nullptr);
    return true;
}

} // namespace

/* Referenced by address: the GIC's third reg entry and the bridge's reg point at this page. */
extern "C" __attribute__((section(".rodata.malum_msi_frame"), aligned(16384), used))
const uint32_t ravyn_apple_usb_msi_frame[1024] = {0u, 0u, kMsiTyper};

#define MALUM_HOOK __attribute__((section(".text.malum_hooks"), used))

extern "C" MALUM_HOOK uint32_t ravyn_apple_usb_cfg_read32(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFCu, 4u);
}
extern "C" MALUM_HOOK uint32_t ravyn_apple_usb_cfg_read16(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFEu, 2u);
}
extern "C" MALUM_HOOK uint32_t ravyn_apple_usb_cfg_read8(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFFu, 1u);
}
extern "C" MALUM_HOOK void ravyn_apple_usb_cfg_write32(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFCu, 4u, v);
}
extern "C" MALUM_HOOK void ravyn_apple_usb_cfg_write16(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFEu, 2u, v & 0xFFFFu);
}
extern "C" MALUM_HOOK void ravyn_apple_usb_cfg_write8(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFFu, 1u, v & 0xFFu);
}

extern "C" MALUM_HOOK IOReturn ravyn_apple_usb_resolve_irq(void *, void *, uint32_t device, uint32_t pin,
                                                           uint32_t *irq) {
    if (!irq) return kIOReturnBadArgument;
    if (device != 0u || pin != 0u) return kIOReturnUnsupported;
    *irq = kIntId;
    return kIOReturnSuccess;
}

/* Runs first in AppleUSBXHCIPCI::start. Nothing here fills in a wired interrupt for the PCI device, so do what the
 * platform's resolver would; setDeviceInterrupts ignores its first argument (apple_usb_patches.py checks). */
extern "C" MALUM_HOOK void ravyn_apple_usb_prestart(void *, void *nub) {
    if (!bring_up()) {
        klog("[ALTRA-USB] controller not usable\n");
        return;
    }
    uint32_t vector = kIntId;
    const IOReturn r =
        kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(nullptr, nub, &vector, 1u);
    klog("[ALTRA-USB] INTA -> INTID %u: %#x\n", kIntId, r);
}

/* Replaces the first instruction of AppleUSBXHCIPCI::start, a hint that does nothing on this CPU. */
__asm__(".pushsection .text.malum_hooks,\"ax\"\n"
        ".p2align 2\n"
        ".globl ravyn_apple_usb_xhcipci_start_hook\n"
        "ravyn_apple_usb_xhcipci_start_hook:\n"
        "  stp  x29, x30, [sp, #-32]!\n"
        "  mov  x29, sp\n"
        "  stp  x0, x1, [sp, #16]\n"
        "  bl   ravyn_apple_usb_prestart\n"
        "  ldp  x0, x1, [sp, #16]\n"
        "  ldp  x29, x30, [sp], #32\n"
        "  b    kpi_AppleUSBXHCIPCI_start + 4\n"
        ".popsection\n");
