// SPDX-License-Identifier: MIT
/* The Astra's Intel I210 network port as the BSD interface igb0. i210.hpp drives the hardware; this file finds the
 * card, moves frames between it and XNU's network stack, and polls. The interface functions and the values they take
 * follow Malum's eth_rp1_macb.cpp.
 *
 * It is a plain BSD interface, not an IOEthernetInterface: macOS doesn't list it as a network service, so
 * altra-setup/igb0-dhcp.sh asks for its address, as usb_ethernet does for feth0. The name keeps clear of en0 and up,
 * which macOS gives to its own drivers' interfaces (en0 is the BMC's USB adapter).
 *
 * Runs only if machines/NAME.conf has the port (astra-machine). Boot-arg altra_i210=0 leaves it alone. */

#include "altra_machine.hpp"
#include "i210_altra.hpp"
#include "i210.hpp"
#include "malum_platform.hpp"
#include "vma2_kpi.hpp"

using namespace ravyn;

namespace {

struct Io {
    MmioRegion regs;
    uint32_t rd(uint32_t reg) const { return regs.rd32(reg); }
    void wr(uint32_t reg, uint32_t value) const { regs.wr32(reg, value); }
    void sleep_ms(uint32_t ms) const { kpi_IOSleep(ms); }
    void delay_us(uint32_t us) const { udelay(us); }
};

struct Driver {
    i210::Nic<Io> nic;
    IOLock *lock; /* the transmit ring, listen() and resets; only the polling thread receives */
    ifnet_t ifp;
    i210::Link link;
    bool up, promiscuous, dead;
    uint32_t tx_full, no_mbuf, missed;
};
Driver *g; /* set once, before the interface exists */

constexpr uint32_t kMaxBridges = 4u;
constexpr uint64_t kBusyUs = 1000u; /* after a frame, poll without sleeping for this long */
constexpr uint32_t kRxBudget = 128u;

/* XNU: sys/sockio.h, net/if.h, net/if_media.h, net/kpi_interface.h, net/net_kev.h, sys/kern_event.h */
constexpr uint32_t kEther = 6u, kFamilyEthernet = 2u, kDltEthernet = 1u;
constexpr uint16_t kUp = 0x1u, kBroadcast = 0x2u, kRunning = 0x40u, kPromiscuous = 0x100u, kSimplex = 0x800u;
constexpr uint16_t kMulticast = 0x8000u;
constexpr unsigned long kSetFlags = 0x80206910ul, kAddMulticast = 0x80206931ul, kDelMulticast = 0x80206932ul;
constexpr unsigned long kSetMtu = 0x80206934ul, kGetMedia32 = 0xC0286938ul, kGetMedia64 = 0xC0306938ul;
constexpr unsigned long kGetXMedia32 = 0xC0286948ul, kGetXMedia64 = 0xC0306948ul;
constexpr errno_t kEinval = 22, kEnobufs = 55;
constexpr int kMediaEther = 0x20, kMediaFull = 0x100000, kMediaHalf = 0x200000, kMediaValid = 1, kMediaActive = 2;

struct MediaRequest { /* ifmediareq up to its list, which is never filled in */
    char name[16];
    int current, mask, status, active, count;
};
struct MtuRequest {
    char name[16];
    int mtu;
};
struct LinkEvent { /* kern_event_msg with a net_event_data */
    uint32_t size, vendor, event_class, subclass, id, code;
    uint32_t family, unit;
    char name[16];
};

bool worth_logging(uint32_t n) { return (n & (n - 1u)) == 0u; } /* the 1st, 2nd, 4th, 8th... */

/* Whole 16-byte steps, so up to 15 bytes too many: both buffers have room. Normal memory, where unaligned access is
 * fine; the compiler, told to allow for device memory (-mstrict-align), would copy bytes. */
void copy_frame(uint8_t *to, const uint8_t *from, uint32_t length) {
    for (uint32_t i = 0; i < length; i += 16u) {
        uint64_t a, b;
        __asm__ volatile("ldp %0, %1, [%2]\n stp %0, %1, [%3]" : "=&r"(a), "=&r"(b) : "r"(from + i), "r"(to + i) : "memory");
    }
}

/* ---- Interface ---- */

errno_t output(ifnet_t ifp, mbuf_t m) {
    if (!m) return 0;
    const size_t length = kpi_mbuf_pkthdr_len(m);
    if (length < i210::kFrameMin || length > i210::kFrameMax) {
        kpi_mbuf_freem(m);
        kpi_ifnet_stat_increment_out(ifp, 0u, 0u, 1u);
        return 0;
    }
    kpi_bpf_tap_out(ifp, kDltEthernet, m, nullptr, 0u);
    kpi_IOLockLock(g->lock);
    uint8_t *buf = nullptr;
    bool open = false;
    /* The stack doesn't wait for room, so a burst longer than the ring does, for up to 40 frames' time. */
    for (uint32_t i = 0; i < 50u; ++i) {
        open = g->up && g->link.up && !g->dead;
        buf = open ? g->nic.reserve() : nullptr;
        if (buf || !open) break;
        kpi_IOLockUnlock(g->lock);
        udelay(10u);
        kpi_IOLockLock(g->lock);
    }
    if (buf) {
        kpi_mbuf_copydata(m, 0u, length, buf);
        g->nic.send(static_cast<uint32_t>(length));
    }
    const uint32_t full = open && !buf ? ++g->tx_full : 0u;
    kpi_IOLockUnlock(g->lock);
    kpi_mbuf_freem(m);
    if (full != 0u && worth_logging(full)) klog("[ALTRA-I210] transmit ring full, %u frames dropped\n", full);
    kpi_ifnet_stat_increment_out(ifp, buf ? 1u : 0u, buf ? length : 0u, full != 0u ? 1u : 0u);
    return full != 0u ? kEnobufs : 0;
}

errno_t ioctl(ifnet_t ifp, unsigned long command, void *data) {
    switch (command) {
    case kSetFlags: {
        const uint16_t flags = kpi_ifnet_flags(ifp);
        kpi_IOLockLock(g->lock);
        g->up = (flags & kUp) != 0u;
        g->promiscuous = (flags & kPromiscuous) != 0u;
        if (!g->dead) g->nic.listen(g->up, g->promiscuous);
        kpi_IOLockUnlock(g->lock);
        return kpi_ifnet_set_flags(ifp, g->up ? kRunning : 0u, kRunning);
    }
    case kAddMulticast:
    case kDelMulticast:
        return 0; /* the card takes all multicast; the stack picks */
    case kSetMtu: {
        const int mtu = data ? static_cast<const MtuRequest *>(data)->mtu : 0;
        if (mtu < 68 || mtu > 1500) return kEinval;
        return kpi_ifnet_set_mtu(ifp, static_cast<uint32_t>(mtu));
    }
    case kGetMedia32:
    case kGetMedia64:
    case kGetXMedia32:
    case kGetXMedia64: {
        if (!data) return kEinval;
        auto *r = static_cast<MediaRequest *>(data);
        const i210::Link link = g->link;
        r->current = kMediaEther; /* negotiated */
        r->mask = 0;
        r->status = kMediaValid | (link.up ? kMediaActive : 0);
        r->active = kMediaEther;
        if (link.up)
            r->active |= (link.mbps == 1000u ? 16 : link.mbps == 100u ? 6 : 3) | (link.full ? kMediaFull : kMediaHalf);
        r->count = 0;
        return 0;
    }
    default:
        return kpi_ether_ioctl(ifp, static_cast<uint32_t>(command), data);
    }
}

bool attach(const uint8_t mac[6]) {
    static constexpr uint8_t kAll[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    ifnet_init_params init{};
    init.uniqueid = "altra-i210";
    init.uniqueid_len = 10u;
    init.name = "igb";
    init.family = kFamilyEthernet;
    init.type = kEther;
    init.output = output;
    init.demux = kpi_ether_demux;
    init.add_proto = kpi_ether_add_proto;
    init.del_proto = kpi_ether_del_proto;
    init.check_multi = kpi_ether_check_multi;
    init.framer = kpi_ether_frameout;
    init.softc = g;
    init.ioctl = ioctl;
    init.broadcast_addr = kAll;
    init.broadcast_len = 6u;
    errno_t e = kpi_ifnet_allocate(&init, &g->ifp);
    if (e != 0 || !g->ifp) {
        klog("[ALTRA-I210] ifnet_allocate: %d\n", e);
        return false;
    }
    kpi_ifnet_set_mtu(g->ifp, 1500u);
    kpi_ifnet_set_addrlen(g->ifp, 6u);
    kpi_ifnet_set_hdrlen(g->ifp, 14u);
    kpi_ifnet_set_flags(g->ifp, kBroadcast | kSimplex | kMulticast, 0xFFFFu);
    sockaddr_dl address{};
    address.sdl_len = sizeof(address);
    address.sdl_family = 18u; /* AF_LINK */
    address.sdl_type = kEther;
    address.sdl_alen = 6u;
    mem_copy(address.sdl_data, mac, 6u);
    e = kpi_ifnet_attach(g->ifp, &address);
    if (e != 0) {
        klog("[ALTRA-I210] ifnet_attach: %d\n", e);
        return false;
    }
    kpi_bpfattach(g->ifp, kDltEthernet, 14u);
    return true;
}

/* ---- Polling ---- */

uint32_t receive() {
    mbuf_t first = nullptr, last = nullptr;
    ifnet_stat_increment_param stats{};
    const uint32_t errors = g->nic.rx_errors;
    const uint32_t n = g->nic.receive(kRxBudget, [&](const uint8_t *frame, uint32_t length) {
        mbuf_t m = nullptr;
        unsigned int chunks = 1u;
        if (kpi_mbuf_allocpacket(1u /* don't wait */, i210::kBufSize, &chunks, &m) != 0 || !m) {
            ++stats.dropped;
            if (worth_logging(++g->no_mbuf)) klog("[ALTRA-I210] no mbuf, %u frames dropped\n", g->no_mbuf);
            return;
        }
        /* the IP header lands on a 4-byte boundary; the stack wants the packet to start after the Ethernet header */
        uint8_t *at = static_cast<uint8_t *>(kpi_mbuf_data(m)) + 2;
        copy_frame(at, frame, length);
        kpi_mbuf_pkthdr_setheader(m, at);
        kpi_mbuf_setdata(m, at + 14, length - 14u);
        kpi_mbuf_pkthdr_setlen(m, length - 14u);
        kpi_mbuf_pkthdr_setrcvif(m, g->ifp);
        kpi_mbuf_setnextpkt(m, nullptr);
        kpi_bpf_tap_in(g->ifp, kDltEthernet, m, at, 14u);
        if (last) kpi_mbuf_setnextpkt(last, m);
        else first = m;
        last = m;
        ++stats.packets_in;
        stats.bytes_in += length;
    });
    stats.errors_in = g->nic.rx_errors - errors;
    if (first) kpi_ifnet_input_extended(g->ifp, first, last, &stats);
    return n;
}

void report_link(const i210::Link &link) {
    klog("[ALTRA-I210] link %s %u Mbit/s %s duplex\n", link.up ? "up" : "down", link.mbps, link.full ? "full" : "half");
    kpi_ifnet_set_baudrate(g->ifp, link.mbps * 1000000ull);
    LinkEvent e{};
    e.size = sizeof(e);
    e.vendor = e.event_class = 1u;  /* KEV_VENDOR_APPLE, KEV_NETWORK_CLASS */
    e.subclass = 2u;                /* KEV_DL_SUBCLASS */
    e.code = link.up ? 13u : 12u;   /* KEV_DL_LINK_ON, KEV_DL_LINK_OFF */
    e.family = kFamilyEthernet;
    mem_copy(e.name, "igb", 4u);
    kpi_ifnet_event(g->ifp, &e);
}

/* Once a second. False once the card is gone from the bus. */
bool check() {
    kpi_IOLockLock(g->lock);
    const char *failed = nullptr;
    const i210::Link before = g->link;
    const uint32_t missed = g->nic.missed();
    if (g->nic.gone()) {
        failed = "the card is gone from the bus";
    } else {
        g->link = g->nic.link();
        if (g->link.up && before.up && g->nic.stuck()) {
            klog("[ALTRA-I210] transmit stuck: resetting the card\n");
            failed = g->nic.start(g->promiscuous);
            if (!failed && !g->up) g->nic.listen(false, false);
            if (!failed) failed = g->nic.start_phy();
        }
        g->missed += missed;
    }
    if (failed) {
        g->dead = true;
        g->link = {};
    }
    const i210::Link now = g->link;
    kpi_IOLockUnlock(g->lock);
    if (!(now == before)) report_link(now);
    if (failed) klog("[ALTRA-I210] stopped: %s\n", failed);
    else if (missed != 0u) klog("[ALTRA-I210] %u frames missed, %u in all: polled too late\n", missed, g->missed);
    return !failed;
}

/* ---- Start ---- */

bool open_card(MmioRegion *regs) {
    MmioRegion cfg{};
    uint64_t bar = 0;
    return i210_altra::prepare_card(&cfg, &bar) && regs->map(bar, i210::kRegsSize);
}

bool allocate(i210::Area *area, size_t bytes) {
    platform::DeviceDmaRegion region{}; /* never freed */
    if (!region.alloc((bytes + kHostPageSize - 1u) & ~(kHostPageSize - 1u), kHostPageSize)) return false;
    area->va = static_cast<uint8_t *>(kpi_IOBufferMemoryDescriptor_getBytesNoCopy(region.desc));
    area->pa = region.phys;
    return true;
}

void run(void *) {
    Io io{};
    if (!open_card(&io.regs)) {
        klog("[ALTRA-I210] no usable card in the device tree's /chosen\n");
        return;
    }
    i210::Memory memory{};
    auto *driver = static_cast<Driver *>(kpi_IOMallocData(sizeof(Driver)));
    if (!driver || !allocate(&memory.rx_ring, i210::kRingBytes) || !allocate(&memory.tx_ring, i210::kRingBytes) ||
        !allocate(&memory.rx_bufs, i210::kBufBytes) || !allocate(&memory.tx_bufs, i210::kBufBytes)) {
        klog("[ALTRA-I210] no memory\n");
        return;
    }
    mem_zero(driver, sizeof(Driver));
    driver->lock = kpi_IOLockAlloc();
    if (!driver->lock) return;
    driver->nic.init(io, memory);
    g = driver;
    const char *failed = g->nic.start(false);
    if (!failed) {
        g->nic.listen(false, false); /* until the interface is up */
        failed = g->nic.start_phy();
    }
    if (failed) {
        klog("[ALTRA-I210] %s (CTRL %#x STATUS %#x)\n", failed, io.rd(i210::kCtrl), io.rd(i210::kStatus));
        return;
    }
    uint8_t mac[6];
    g->nic.mac(mac);
    if (!attach(mac)) return;
    klog("[ALTRA-I210] igb0 %02x:%02x:%02x:%02x:%02x:%02x, PHY %#x\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
         g->nic.phy_id);
    /* else a busy user space can hold up the thread for seconds (vma2_kpi.hpp) */
    const int kr = make_current_thread_realtime(2000u, 500u);
    if (kr != 0) klog("[ALTRA-I210] no real-time policy: %d\n", kr);

    uint64_t last_frame = 0, last_check = 0;
    for (;;) {
        const uint32_t n = receive();
        const uint64_t now = now_usec();
        if (n != 0u) last_frame = now;
        if (now - last_check >= 1000000u) {
            last_check = now;
            if (!check()) return;
        }
        if (n == kRxBudget) continue;
        if (now - last_frame < kBusyUs) udelay(5u);
        else kpi_IOSleep(1u);
    }
}

} // namespace

/* Turns on memory decode and bus mastering on the bridges above the card and on the card, and turns No Snoop and
 * relaxed ordering off, so its DMA is coherent with the CPU's caches and arrives in order. 32-bit accesses only: Linux
 * has a quirk for Altras whose config space takes no others. */
bool i210_altra::prepare_card(MmioRegion *card, uint64_t *bar_pa) {
    uint64_t ecam = 0, smmu_pa = 0, cfg_offset = 0, id = 0, bar = 0;
    uint8_t bridges[8u * kMaxBridges];
    const uint32_t bridge_bytes = machine::property("malum-eth-bridges", bridges, sizeof(bridges));
    if (!machine::number("malum-eth-ecam", &ecam) || !machine::number("malum-eth-smmu", &smmu_pa) ||
        !machine::number("malum-eth-cfg", &cfg_offset) || !machine::number("malum-eth-id", &id) ||
        !machine::number("malum-eth-bar", &bar) || bridge_bytes == 0u || bridge_bytes % 8u != 0u)
        return false; /* no port in machines/NAME.conf */
    MmioRegion smmu{}, cfg{};
    if (!smmu.map(smmu_pa, 0x1000u) || !cfg.map(ecam + cfg_offset, 0x1000u)) return false;
    const uint32_t cr0 = smmu.rd32(0x20u), gbpa = smmu.rd32(0x44u);
    if ((cr0 & 1u) != 0u || (gbpa & (1u << 20)) != 0u) {
        klog("[ALTRA-I210] SMMU CR0 %#x GBPA %#x: DMA is translated or blocked\n", cr0, gbpa);
        return false;
    }
    for (uint32_t i = 0; i < bridge_bytes; i += 8u) {
        uint64_t offset = 0;
        for (uint32_t b = 8u; b-- > 0u;) offset = offset << 8 | bridges[i + b];
        MmioRegion bridge{};
        if (!bridge.map(ecam + offset, 0x1000u)) return false;
        const uint32_t command = bridge.rd32(4u), type = bridge.rd32(0xCu) >> 16 & 0x7Fu;
        klog("[ALTRA-I210] bridge %#x command %#x buses %#x\n", bridge.rd32(0u), command & 0xFFFFu, bridge.rd32(0x18u));
        if (type != 1u) return false;
        bridge.wr32(4u, (command & 0xFFFFu) | 6u); /* the upper half is write-1-to-clear status */
    }
    const uint32_t found = cfg.rd32(0u), command = cfg.rd32(4u), bar0 = cfg.rd32(0x10u);
    klog("[ALTRA-I210] id %#x command %#x BAR0 %#x\n", found, command & 0xFFFFu, bar0);
    if (found != id || found != i210::kId || (bar0 & 7u) != 0u || (bar0 & ~0xFu) != bar) return false;
    uint32_t cap = cfg.rd32(0x34u) & 0xFCu;
    for (int i = 0; i < 48 && cap >= 0x40u; ++i) {
        const uint32_t head = cfg.rd32(cap);
        if ((head & 0xFFu) == 0x10u) break;
        cap = head >> 8 & 0xFCu;
    }
    if (cap < 0x40u) return false;
    const uint32_t control = cfg.rd32(cap + 8u) & 0xFFFFu;
    cfg.wr32(cap + 8u, control & ~(1u << 11 | 1u << 4));
    cfg.wr32(4u, (command & 0xFFFFu) | 1u << 10 | 6u); /* and no INTx */
    klog("[ALTRA-I210] PCIe DevCtl %#x -> %#x\n", control, cfg.rd32(cap + 8u) & 0xFFFFu);
    *card = cfg;
    *bar_pa = bar;
    return true;
}

bool i210_altra::for_apple() {
    uint64_t apple = 0;
    return machine::number("malum-eth-apple", &apple) && apple != 0u;
}

/* In its own thread, so the network can't hold up the boot. */
void altra_start_i210() noexcept {
    uint32_t on = 1u;
    kpi_PE_parse_boot_argn("altra_i210", &on, sizeof(on));
    if (on != 0u && i210_altra::for_apple()) klog("[ALTRA-I210] left to Apple's driver\n");
    else if (on != 0u) kpi_IOCreateThread(run, nullptr);
    else klog("[ALTRA-I210] altra_i210=0: left alone\n");
}
