// SPDX-License-Identifier: MIT
/* Gives Apple's AppleUSBXHCIPCI the Astra's USB controller (ASMedia ASM3042, 0003:04:00.0).
 *
 * The method is Malum's docs/APPLE-USB-STACK.md: AppleVirtualPlatformPCIE runs as the PCI bridge with its config
 * accessors redirected here, so macOS sees one PCI function. This controller is cache-coherent, reaches all RAM and
 * needs none of Malum's DMA and cache hooks.
 * pack_altra.py adds the /arm-io/pcie node; without it none of this code runs. */

#include "malum_platform.hpp"
#include "altra_machine.hpp"
#include "gpu_pci_altra.hpp"
#include "i210_altra.hpp"
#include "vma2_kpi.hpp"

extern "C" malum::IOReturn kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(
    void *resolver, void *nub, uint32_t *vectors, uint32_t count);

using namespace malum;

namespace {

/* From machines/NAME.conf (altra_machine.hpp): the controller's segment's ECAM and SMMUv3 (MCFG, IORT), its config
 * space offset there, its IDs, the BAR firmware gave it (pack_altra.py maps that address), its INTA as a GIC
 * interrupt, the GIC distributor and the boot CPU. */
uint64_t g_ecam, g_smmu, g_cfg_offset, g_device_id, g_bar_pa, g_intid, g_gicd_pa, g_boot_mpidr;
constexpr uint32_t kBarMask = 0xFFF00000u; /* claims 1 MiB, within the bridge window, so it can't be moved */
constexpr uint32_t kGicdIrouter = 0x6000u;

/* AppleVirtualPlatformPCIEMSIController panics unless MSI_TYPER has bit 31. The function below has no MSI
 * capability, so the vectors are never used. */
constexpr uint32_t kMsiTyper = 0x80000000u | (1000u << 16) | 8u;

uint32_t g_cfg[16] = {
    0u, 0u, 0x0C033000u, 0u, 0u, 0u, 0u, 0u, /* IDs and BAR: bring_up */
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0x00000100u, /* subsystem: bring_up; INTA */
};
constexpr uint32_t kSbrnDword = 0x60u / 4u; /* serial bus release 3.0, default frame length */
MmioRegion g_xhci, g_pci, g_gicd;
uint32_t g_op;

bool load_machine() {
    using machine::number;
    return number("malum-usb-ecam", &g_ecam) && number("malum-usb-smmu", &g_smmu) &&
           number("malum-usb-cfg", &g_cfg_offset) && number("malum-usb-id", &g_device_id) &&
           number("malum-usb-bar", &g_bar_pa) && number("malum-usb-intid", &g_intid) && g_intid < 1020u &&
           number("malum-gicd", &g_gicd_pa) && number("malum-boot-mpidr", &g_boot_mpidr);
}

/* Apple's bridge reads the config space before AppleUSBXHCIPCI starts, so the machine's values come in at the first read */
bool prepare() {
    static int state; /* 0 not yet, 1 ready, -1 not usable */
    if (state == 0) {
        state = -1;
        if (!load_machine()) {
            klog("[ALTRA-USB] no USB controller in the device tree's /chosen\n");
            return false;
        }
        if (!g_pci.map(g_ecam + g_cfg_offset, 0x1000u)) return false;
        g_cfg[0] = static_cast<uint32_t>(g_device_id);
        g_cfg[4] = static_cast<uint32_t>(g_bar_pa);
        g_cfg[11] = g_pci.rd32(0x2Cu); /* subsystem */
        state = 1;
    }
    return state == 1;
}

uint32_t cfg_read_dword(uint32_t space, uint32_t reg) {
    if (((space >> 8) & 0xFFFFu) == gpu_pci::kBdf) return gpu_pci::read_dword(reg);
    if (((space >> 8) & 0xFFFFu) == i210_altra::kBdf) return i210_altra::read_dword(reg);
    if (((space >> 8) & 0xFFFFu) != 0u || !prepare()) return 0xFFFFFFFFu; /* 00:00.0 */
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
    if (((space >> 8) & 0xFFFFu) == gpu_pci::kBdf) return gpu_pci::write(reg, width, value);
    if (((space >> 8) & 0xFFFFu) == i210_altra::kBdf) return i210_altra::write(reg, width, value);
    if (((space >> 8) & 0xFFFFu) != 0u || !prepare()) return;
    uint32_t writable = reg / 4u == 1u ? 0x0546u : reg / 4u == 4u ? kBarMask : reg / 4u == 15u ? 0xFFu : 0u;
    const uint32_t shift = 8u * (reg & 3u);
    writable &= (width == 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u) << shift;
    if (writable == 0u) return;
    uint32_t &word = g_cfg[reg / 4u];
    word = (word & ~writable) | ((value << shift) & writable);
}

/* No interrupt from the controller reaches XNU, wired or message-signaled (docs/HARDWARE.md, open question), so make its
 * GIC interrupt pending every millisecond. Apple's handler then runs as usual. The method is Malum's. */
void raise_interrupts(void *) {
    for (;;) {
        kpi_IOSleep(1u);
        g_gicd.wr32(0x200u + static_cast<uint32_t>(g_intid / 32u * 4u), 1u << (g_intid % 32u)); /* GICD_ISPENDR */
    }
}

bool bring_up() {
    MmioRegion smmu{};
    if (!prepare() || !smmu.map(g_smmu, 0x1000u) || !g_gicd.map(g_gicd_pa, 0x10000u)) return false;
    const uint32_t cr0 = smmu.rd32(0x20u), gbpa = smmu.rd32(0x44u);
    const uint32_t id = g_pci.rd32(0u), bar = g_pci.rd32(0x10u);
    klog("[ALTRA-USB] id %#x BAR0 %#x:%#x SMMU CR0 %#x GBPA %#x\n", id, g_pci.rd32(0x14u), bar, cr0, gbpa);
    if ((cr0 & 1u) != 0u || (gbpa & (1u << 20)) != 0u) return false; /* DMA would be translated or blocked */
    if (id != g_device_id || (bar & ~0xFu) != g_bar_pa || g_pci.rd32(0x14u) != 0u) return false;
    /* Memory space and bus master on, INTx not disabled. The upper half is write-1-to-clear status. */
    g_pci.wr32(0x04u, 0x0006u);

    if (!g_xhci.map(g_bar_pa, 0x8000u)) return false;
    g_op = g_xhci.rd32(0u) & 0xFFu;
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
    const auto irouter = static_cast<uint32_t>(kGicdIrouter + 8u * g_intid);
    g_gicd.wr32(irouter + 4u, static_cast<uint32_t>(g_boot_mpidr >> 32));
    g_gicd.wr32(irouter, static_cast<uint32_t>(g_boot_mpidr));
    kpi_IOCreateThread(raise_interrupts, nullptr);
    return true;
}

} // namespace

/* Referenced by address: the GIC's third reg entry and the bridge's reg point at this page. */
extern "C" __attribute__((section(".rodata.malum_msi_frame"), aligned(16384), used))
const uint32_t malum_apple_usb_msi_frame[1024] = {0u, 0u, kMsiTyper};

#define MALUM_HOOK __attribute__((section(".text.malum_hooks"), used))

extern "C" MALUM_HOOK uint32_t malum_apple_usb_cfg_read32(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFCu, 4u);
}
extern "C" MALUM_HOOK uint32_t malum_apple_usb_cfg_read16(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFEu, 2u);
}
extern "C" MALUM_HOOK uint32_t malum_apple_usb_cfg_read8(void *, uint32_t space, uint32_t offset) {
    return cfg_read(space, offset & 0xFFu, 1u);
}
extern "C" MALUM_HOOK void malum_apple_usb_cfg_write32(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFCu, 4u, v);
}
extern "C" MALUM_HOOK void malum_apple_usb_cfg_write16(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFEu, 2u, v & 0xFFFFu);
}
extern "C" MALUM_HOOK void malum_apple_usb_cfg_write8(void *, uint32_t space, uint32_t offset, uint32_t v) {
    cfg_write(space, offset & 0xFFu, 1u, v & 0xFFu);
}

extern "C" MALUM_HOOK IOReturn malum_apple_usb_resolve_irq(void *, void *, uint32_t device, uint32_t pin,
                                                           uint32_t *irq) {
    if (!irq) return kIOReturnBadArgument;
    if (device != 0u || pin != 0u || !prepare()) return kIOReturnUnsupported;
    *irq = static_cast<uint32_t>(g_intid);
    return kIOReturnSuccess;
}

/* Runs first in AppleUSBXHCIPCI::start. Nothing here fills in a wired interrupt for the PCI device, so do what the
 * platform's resolver would; setDeviceInterrupts ignores its first argument (apple_usb_patches.py checks). */
extern "C" MALUM_HOOK void malum_apple_usb_prestart(void *, void *nub) {
    if (!bring_up()) {
        klog("[ALTRA-USB] controller not usable\n");
        return;
    }
    auto vector = static_cast<uint32_t>(g_intid);
    const IOReturn r =
        kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(nullptr, nub, &vector, 1u);
    klog("[ALTRA-USB] INTA -> INTID %u: %#x\n", vector, r);
}

/* Replaces the first instruction of AppleUSBXHCIPCI::start, a hint that does nothing on this CPU. */
__asm__(".pushsection .text.malum_hooks,\"ax\"\n"
        ".p2align 2\n"
        ".globl malum_apple_usb_xhcipci_start_hook\n"
        "malum_apple_usb_xhcipci_start_hook:\n"
        "  stp  x29, x30, [sp, #-32]!\n"
        "  mov  x29, sp\n"
        "  stp  x0, x1, [sp, #16]\n"
        "  bl   malum_apple_usb_prestart\n"
        "  ldp  x0, x1, [sp, #16]\n"
        "  ldp  x29, x30, [sp], #32\n"
        "  b    kpi_AppleUSBXHCIPCI_start + 4\n"
        ".popsection\n");
