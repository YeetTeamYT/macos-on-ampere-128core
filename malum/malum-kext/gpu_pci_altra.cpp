// SPDX-License-Identifier: MIT
/* Lists the machine's PCIe GPU (an RX 460 on the Astra) on Apple's emulated PCI bridge, so IOPCIFamily makes a nub
 * for it and ioreg and System Information show it. Nothing drives it yet.
 *
 * macOS sees a copy of the GPU's config space, taken once from ECAM, never the card: no write reaches the device.
 * The copy hides what IOPCIFamily would act on before there is a driver: the BARs and ROM (the bridge has one
 * window, the USB controller's, and its configurator may move BARs inside it), the interrupt pin, power management
 * (IOPCIFamily would wait for a D0 that no write can bring), MSI and MSI-X, the extended capabilities, and the other
 * functions (the HDMI audio). */

#include "gpu_pci_altra.hpp"
#include "altra_machine.hpp"
#include "vma2_kpi.hpp"

using namespace ravyn;

namespace {

constexpr uint32_t kCapPm = 0x01u, kCapMsi = 0x05u, kCapMsix = 0x11u;
uint32_t g_cfg[64]; /* 0x00-0xFF */
int g_state;        /* 0 not yet, 1 listed, -1 none */

uint8_t byte_at(uint32_t off) { return static_cast<uint8_t>(g_cfg[off / 4u] >> (8u * (off & 3u))); }

void set_byte(uint32_t off, uint8_t v) {
    const uint32_t shift = 8u * (off & 3u);
    g_cfg[off / 4u] = (g_cfg[off / 4u] & ~(0xFFu << shift)) | static_cast<uint32_t>(v) << shift;
}

/* Unlinks power management, MSI and MSI-X from the capability list; at most 48 entries fit in 0x40-0xFF. */
void hide_caps() {
    uint32_t link = 0x34u;
    for (int i = 0; i < 48; ++i) {
        const uint8_t cap = byte_at(link) & 0xFCu;
        if (cap < 0x40u) return;
        const uint8_t id = byte_at(cap);
        klog("[ALTRA-GPU] capability %#x at %#x, next dword %#x\n", id, cap, g_cfg[cap / 4u + 1u]); /* PM: PMCSR */
        if (id == kCapPm || id == kCapMsi || id == kCapMsix)
            set_byte(link, byte_at(cap + 1u)); /* the previous entry skips this one */
        else
            link = cap + 1u;
    }
}

/* System Information lists only PCI devices with a slot name. IOPCIFamily did not take one from a DeviceTree node
 * for this device (m13-gpupci4 to 6), so it goes on the nub once that exists. */
void name_slot(void *) {
    const auto obj = [](auto *p) { return reinterpret_cast<OSObject *>(p); };
    for (int i = 0; i < 600; ++i, kpi_IOSleep(100u)) {
        OSDictionary *match = kpi_IOService_serviceMatching("IOPCIDevice", nullptr);
        OSObject *props = kpi_OSDictionary_withCapacity(1u);
        OSObject *where = kpi_OSString_withCString("0:1:0");
        IOService *nub = nullptr;
        if (match && props && where && kpi_OSDictionary_setObject(props, "pcidebug", where) &&
            kpi_OSDictionary_setObject(obj(match), "IOPropertyMatch", props))
            nub = kpi_IOService_copyMatchingService(match);
        if (where) kpi_OSObject_release(where);
        if (props) kpi_OSObject_release(props);
        if (match) kpi_OSObject_release(obj(match));
        if (!nub) continue;
        OSData *slot = kpi_OSData_withBytes("Slot-1", 7u);
        const bool ok = slot && kpi_IORegistryEntry_setPropObj(nub, "AAPL,slot-name", obj(slot));
        if (slot) kpi_OSObject_release(obj(slot));
        kpi_OSObject_release(obj(nub));
        klog("[ALTRA-GPU] slot name on the nub after %d ms: %d\n", i * 100, ok);
        return;
    }
    klog("[ALTRA-GPU] no nub for 00:01.0 after 60 s\n");
}

bool prepare() {
    if (g_state != 0) return g_state == 1;
    g_state = -1;
    uint64_t ecam = 0, cfg = 0, id = 0;
    if (!machine::number("malum-gpu-ecam", &ecam) || !machine::number("malum-gpu-cfg", &cfg) ||
        !machine::number("malum-gpu-id", &id))
        return false; /* no GPU in machines/NAME.conf */
    MmioRegion pci{};
    if (!pci.map(ecam + cfg, 0x1000u)) return false;
    for (uint32_t i = 0; i < 64u; ++i)
        g_cfg[i] = pci.rd32(4u * i);
    klog("[ALTRA-GPU] id %#x class %#x BAR0 %#x:%#x BAR5 %#x\n", g_cfg[0], g_cfg[2] >> 8, g_cfg[5], g_cfg[4], g_cfg[9]);
    if (g_cfg[0] != static_cast<uint32_t>(id)) return false; /* not the card Linux saw, or not answering */
    for (uint32_t i = 4u; i <= 9u; ++i)
        g_cfg[i] = 0u;                     /* BARs: none */
    g_cfg[12] = 0u;                        /* expansion ROM: none */
    g_cfg[1] &= ~0x0007u;                  /* I/O, memory, bus master: off */
    set_byte(0x0Eu, byte_at(0x0Eu) & 0x7Fu); /* one function */
    set_byte(0x3Cu, 0xFFu);                /* interrupt line: unknown */
    set_byte(0x3Du, 0u);                   /* interrupt pin: none */
    hide_caps();
    g_state = 1;
    kpi_IOCreateThread(name_slot, nullptr);
    return true;
}

} // namespace

namespace ravyn::gpu_pci {

uint32_t read_dword(uint32_t reg) {
    if (!prepare()) return 0xFFFFFFFFu;
    return reg < 0x100u ? g_cfg[reg / 4u] : 0u; /* no extended capabilities */
}

void write(uint32_t reg, uint32_t width, uint32_t value) {
    static int logged;
    if (logged < 64) { /* what IOPCIFamily asks of the card, for bring-up */
        ++logged;
        klog("[ALTRA-GPU] write %#x/%u = %#x\n", reg, width, value);
    }
    if (reg >= 0x100u || !prepare()) return;
    /* the copy keeps Command's memory, bus master, parity, SERR and INTx-disable bits and the interrupt line, so
     * IOPCIFamily reads back what it wrote; the card itself is untouched */
    uint32_t writable = reg / 4u == 1u ? 0x0546u : reg / 4u == 15u ? 0xFFu : 0u;
    const uint32_t shift = 8u * (reg & 3u);
    writable &= (width == 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u) << shift;
    g_cfg[reg / 4u] = (g_cfg[reg / 4u] & ~writable) | ((value << shift) & writable);
}

} // namespace ravyn::gpu_pci
