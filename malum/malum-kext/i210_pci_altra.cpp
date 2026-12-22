// SPDX-License-Identifier: MIT
/* Lists the Astra's I210 on Apple's emulated PCI bridge, so Apple's AppleEthernetE1000.dext can drive it and macOS gets
 * an ordinary network service. Only with a payload packed with --apple-i210; our own driver then stays off.
 *
 * No PCIe interrupt reaches XNU (docs/HARDWARE.md, question 8), so the GIC interrupt of the card's INTA is made pending
 * by hand, as usb_altra.cpp does. The dext then reads the card's cause register, and does nothing if it is empty. Its
 * rings hold 127 frames, 1.5 ms of full-size ones, so a millisecond's sleep between interrupts is too long under load:
 * the thread watches the rings' head pointers, which the card moves and anyone may read. */

#include "altra_machine.hpp"
#include "i210.hpp"
#include "i210_altra.hpp"
#include "i210_pci.hpp"
#include "vma2_kpi.hpp"

extern "C" ravyn::IOReturn kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(
    void *resolver, void *nub, uint32_t *vectors, uint32_t count);

using namespace ravyn;

namespace {

constexpr uint32_t kTickUs = 250u;    /* under load: 20 full-size frames */
constexpr uint32_t kBusyTicks = 12u;  /* 3 ms after the last frame, back to sleeping */
constexpr uint32_t kIdleTicks = 10u;  /* interrupts without frames, about 10 ms apart, are for the link */

MmioRegion g_card, g_gicd, g_regs;
i210_pci::Function<MmioRegion> g_function;
uint64_t g_bar, g_intid, g_boot_mpidr;
int g_state; /* 0 not yet, 1 listed, -1 none */

IOService *find_nub() {
    const auto obj = [](auto *p) { return reinterpret_cast<OSObject *>(p); };
    OSDictionary *match = kpi_IOService_serviceMatching("IOPCIDevice", nullptr);
    OSObject *props = kpi_OSDictionary_withCapacity(1u);
    OSObject *where = kpi_OSString_withCString("0:2:0");
    IOService *nub = nullptr;
    if (match && props && where && kpi_OSDictionary_setObject(props, "pcidebug", where) &&
        kpi_OSDictionary_setObject(obj(match), "IOPropertyMatch", props))
        nub = kpi_IOService_copyMatchingService(match);
    if (where) kpi_OSObject_release(where);
    if (props) kpi_OSObject_release(props);
    if (match) kpi_OSObject_release(obj(match));
    return nub;
}

/* The dext starts long after the nub appears, once launchd runs, so its interrupt is there in time. */
void run(void *) {
    IOService *nub = nullptr;
    for (int i = 0; i < 600 && !(nub = find_nub()); ++i) kpi_IOSleep(100u);
    if (!nub) {
        klog("[ALTRA-I210] no nub for 00:02.0 after 60 s\n");
        return;
    }
    const auto irouter = static_cast<uint32_t>(0x6000u + 8u * g_intid);
    g_gicd.wr32(irouter + 4u, static_cast<uint32_t>(g_boot_mpidr >> 32));
    g_gicd.wr32(irouter, static_cast<uint32_t>(g_boot_mpidr));
    auto vector = static_cast<uint32_t>(g_intid);
    const IOReturn r = kpi_AppleVirtualPlatformPCIEInterruptResolver_setDeviceInterrupts(nullptr, nub, &vector, 1u);
    klog("[ALTRA-I210] for Apple's driver: INTA -> INTID %u: %#x\n", vector, r);
    kpi_OSObject_release(reinterpret_cast<OSObject *>(nub));
    if (r != kIOReturnSuccess) return;
    const int kr = make_current_thread_realtime(2000u, 500u); /* else a busy user space can hold it up */
    if (kr != 0) klog("[ALTRA-I210] no real-time policy: %d\n", kr);
    uint32_t heads = 0u, quiet = kBusyTicks;
    for (;;) {
        if (quiet < kBusyTicks) udelay(kTickUs);
        else kpi_IOSleep(1u);
        const uint32_t now = (g_regs.rd32(i210::kRdh) & 0xFFFFu) | g_regs.rd32(i210::kTdh) << 16;
        if (now == 0xFFFFFFFFu) continue; /* in reset or gone: the dext would read the same as its cause */
        if (now != heads) quiet = 0u;
        else if (++quiet >= kBusyTicks + kIdleTicks) quiet = kBusyTicks;
        else if (quiet > kBusyTicks) continue;
        heads = now;
        g_gicd.wr32(0x200u + static_cast<uint32_t>(g_intid / 32u * 4u), 1u << (g_intid % 32u)); /* GICD_ISPENDR */
    }
}

/* Apple's bridge reads the config space long before our kext's start, so the card is readied at the first read. */
bool prepare() {
    if (g_state != 0) return g_state == 1;
    g_state = -1;
    uint32_t on = 1u;
    kpi_PE_parse_boot_argn("altra_i210", &on, sizeof(on));
    uint64_t gicd = 0;
    if (on == 0u || !i210_altra::for_apple()) return false;
    if (!machine::number("malum-eth-intid", &g_intid) || g_intid < 32u || g_intid >= 1020u ||
        !machine::number("malum-gicd", &gicd) || !machine::number("malum-boot-mpidr", &g_boot_mpidr) ||
        !g_gicd.map(gicd, 0x10000u) || !i210_altra::prepare_card(&g_card, &g_bar) ||
        !g_regs.map(g_bar, i210::kRegsSize) || !g_function.load(g_card, static_cast<uint32_t>(g_bar))) {
        klog("[ALTRA-I210] not listed for Apple's driver\n");
        return false;
    }
    g_state = 1;
    kpi_IOCreateThread(run, nullptr);
    return true;
}

} // namespace

namespace ravyn::i210_altra {

uint32_t read_dword(uint32_t reg) { return prepare() ? g_function.read(reg) : 0xFFFFFFFFu; }

void write(uint32_t reg, uint32_t width, uint32_t value) {
    if (!prepare()) return;
    static int logged;
    if (logged < 64) { /* for bring-up */
        ++logged;
        klog("[ALTRA-I210] config write %#x/%u = %#x\n", reg, width, value);
    }
    g_function.write(g_card, reg, width, value);
    const uint32_t bar = g_function.read(0x10u) & i210_pci::kBarMask;
    if (reg / 4u == 4u && bar != g_bar && bar != i210_pci::kBarMask)
        klog("[ALTRA-I210] macOS moved BAR 0 to %#x: the port can't work\n", bar);
}

} // namespace ravyn::i210_altra
