// SPDX-License-Identifier: MIT
/* Bare-metal program for QEMU's arm64 virt machine: the whole network driver, malum-kext/eth_i210_altra.cpp, on QEMU's
 * igb card, with stand-ins for the kernel functions it calls. One thread: the driver's polling loop runs, and the
 * stand-in for IOSleep plays the network stack. */
#include "i210_virt.hpp"
#include "vma2_kpi.hpp"

void altra_start_i210() noexcept;

namespace ravyn {
struct mbuf {
    uint8_t room[i210::kBufSize];
    uint8_t *data, *header;
    size_t length, packet;
    mbuf *next, *next_packet;
    bool used;
};
struct ifnet {
    ifnet_init_params init;
    uint16_t flags;
};
struct IOLock {
    bool held;
};
struct IOBufferMemoryDescriptor {
    uint8_t *data;
    size_t size;
};
} // namespace ravyn

namespace {

constexpr uint32_t kFrames = 2500u, kWindowFrames = 40u;
constexpr uint64_t kSmmu = 0x1000000u, kBridge = 0x2000000u; /* addresses kpi_ml_io_map gives stand-in pages for */
alignas(16384) uint32_t g_smmu_page[4096], g_bridge_page[4096], g_card_page[4096];
mbuf g_mbufs[2048];
uint32_t g_mbufs_used, g_sent, g_seen, g_events, g_taps_in, g_taps_out;
ifnet g_if;
bool g_attached, g_link, g_down_checked, g_in_stack;
uint8_t g_mac[6];
uint64_t g_progress;
uintptr_t g_cfg;

uint8_t pattern(uint32_t number, uint32_t at) { return static_cast<uint8_t>(number * 7u + at); }
uint32_t length_of(uint32_t number) { return 60u + number * 37u % (i210::kFrameMax - 59u); }

mbuf *new_mbuf() {
    for (mbuf &m : g_mbufs) {
        if (m.used) continue;
        m = {};
        m.used = true;
        m.data = m.room;
        ++g_mbufs_used;
        return &m;
    }
    return nullptr;
}

/* As the stack hands it over: the Ethernet header in one mbuf, the rest in a second. */
errno_t transmit(uint32_t number) {
    mbuf *h = new_mbuf(), *b = new_mbuf();
    if (!h || !b) finish("FAIL mbufs leaked", g_mbufs_used);
    const uint32_t length = length_of(number);
    for (uint32_t i = 0; i < 6u; ++i) h->data[i] = 2u, h->data[6u + i] = g_mac[i];
    h->data[12] = 0x88u, h->data[13] = 0xB5u;
    for (uint32_t i = 0; i < 4u; ++i) b->data[i] = static_cast<uint8_t>(number >> (8u * i));
    for (uint32_t i = 18; i < length; ++i) b->data[i - 14u] = pattern(number, i);
    h->length = 14u;
    h->packet = length;
    h->next = b;
    b->length = length - 14u;
    return g_if.init.output(&g_if, h);
}

void set_up(bool up) {
    g_if.flags = static_cast<uint16_t>(up ? g_if.flags | 1u : g_if.flags & ~1u);
    if (g_if.init.ioctl(&g_if, 0x80206910ul, nullptr) != 0) finish("FAIL SIOCSIFFLAGS");
    if (((g_if.flags & 0x40u) != 0u) != up) finish("FAIL IFF_RUNNING", g_if.flags);
}

void stack() {
    if (!g_attached || g_in_stack) return;
    g_in_stack = true;
    if (!g_down_checked) { /* frames sent before the interface is up are dropped, not queued */
        g_down_checked = true;
        transmit(0xFFFFFFFFu);
        if (g_mbufs_used != 0u) finish("FAIL dropped frame not freed", g_mbufs_used);
        set_up(true);
        g_progress = micros();
    }
    if (g_link) {
        while (g_sent < kFrames && g_sent - g_seen < kWindowFrames)
            if (transmit(g_sent++) != 0) finish("FAIL output", g_sent);
    }
    if (micros() - g_progress > 8000000u) finish("FAIL no progress after", g_seen);
    if (g_seen == kFrames) {
        struct { char name[16]; int current, mask, status, active, count; } media{};
        if (g_if.init.ioctl(&g_if, 0xC0306938ul, &media) != 0 || media.status != 3 || media.active != 0x100030)
            finish("FAIL media", static_cast<uint32_t>(media.active));
        struct { char name[16]; int mtu; } mtu{{}, 9000};
        if (g_if.init.ioctl(&g_if, 0x80206934ul, &mtu) == 0) finish("FAIL MTU 9000 taken");
        if (g_mbufs_used != 0u) finish("FAIL mbufs leaked", g_mbufs_used);
        if (g_taps_in != kFrames || g_taps_out != kFrames + 1u) finish("FAIL BPF", g_taps_in);
        /* the config space accesses open_card() made */
        if ((g_bridge_page[1] & 0xFFFFu) != 0x0107u) finish("FAIL bridge command", g_bridge_page[1]);
        if ((g_card_page[1] & 0xFFFFu) != 0x0406u) finish("FAIL card command", g_card_page[1]);
        for (uint32_t c = g_card_page[13] & 0xFCu; c; c = g_card_page[c / 4u] >> 8 & 0xFCu)
            if ((g_card_page[c / 4u] & 0xFFu) == 0x10u && (g_card_page[c / 4u + 2u] & 0x0810u) != 0u)
                finish("FAIL DevCtl", g_card_page[c / 4u + 2u]);
        set_up(false);
        finish("PASS link events", g_events);
    }
    g_in_stack = false;
}

} // namespace

extern "C" {

void ravyn_darwin_iolog_tramp(const char *fmt, const uint64_t *args, size_t count) {
    print("log: ");
    for (; *fmt && *fmt != '\n'; ++fmt) reg(kUart) = static_cast<uint8_t>(*fmt);
    for (size_t i = 0; i < count; ++i) print(" "), print_hex(static_cast<uint32_t>(args[i]));
    print("\n");
}

uintptr_t kpi_ml_io_map(uint64_t pa, uint64_t) {
    if (pa == kSmmu) return reinterpret_cast<uintptr_t>(g_smmu_page);
    if (pa == kEcam + kBridge) return reinterpret_cast<uintptr_t>(g_bridge_page);
    if (pa == (g_cfg & ~0x3FFFul)) return reinterpret_cast<uintptr_t>(g_card_page) - (g_cfg & 0x3FFFu);
    if (pa == kWindow) return kWindow;
    finish("FAIL maps", static_cast<uint32_t>(pa));
}

int kpi_SecureDTLookupEntry(const void *, const char *, const void **entry) {
    *entry = "chosen";
    return 0;
}
int kpi_SecureDTGetProperty(const void *, const char *name, const void **value, unsigned int *size) {
    static uint64_t v;
    const char *n = name + 10; /* malum-eth- */
    if (n[0] == 'a') return -1; /* malum-eth-apple: our driver, not Apple's */
    v = n[0] == 'e' ? kEcam : n[0] == 's' ? kSmmu : n[0] == 'c' ? g_cfg - kEcam : n[0] == 'i' ? i210::kId
        : n[1] == 'a' ? kWindow : kBridge;
    *value = &v;
    *size = 8u;
    return 0;
}
ravyn::IORegistryEntry *kpi_IORegistryEntry_fromPath(const char *, const ravyn::IORegistryPlane *, char *, int *,
                                                     ravyn::IORegistryEntry *) { return nullptr; }
const ravyn::OSObject *kpi_IORegistryEntry_getProperty(const void *, const char *) { return nullptr; }
const void *kpi_OSData_getBytesNoCopy(const ravyn::OSObject *) { return nullptr; }
unsigned int kpi_OSData_getLength(const ravyn::OSObject *) { return 0u; }
void kpi_OSObject_release(const ravyn::OSObject *) {}
int kpi_PE_parse_boot_argn(const char *, void *, int) { return 0; }

void *kpi_IOMallocData(size_t size) {
    alignas(16) static uint8_t heap[65536];
    if (size > sizeof(heap)) finish("FAIL kpi_IOMallocData", static_cast<uint32_t>(size));
    return memset(heap, 0xA5, size); /* the driver must not count on zeros */
}
ravyn::IOBufferMemoryDescriptor *kpi_IOBufferMemoryDescriptor_withOptions(uint32_t, size_t size, size_t) {
    alignas(16384) static uint8_t memory[5u << 20];
    static size_t used;
    static IOBufferMemoryDescriptor list[4];
    static uint32_t n;
    if (n == 4u || used + size > sizeof(memory)) finish("FAIL DMA memory");
    list[n] = {memory + used, size};
    used += size;
    return &list[n++];
}
ravyn::IOReturn kpi_IOGeneralMemoryDescriptor_prepare(ravyn::IOMemoryDescriptor *, ravyn::IODirection) { return 0; }
ravyn::IOReturn kpi_IOGeneralMemoryDescriptor_complete(ravyn::IOMemoryDescriptor *, ravyn::IODirection) { return 0; }
ravyn::addr64_t kpi_IOGeneralMemoryDescriptor_getPhysicalSegment(ravyn::IOMemoryDescriptor *d, ravyn::IOByteCount,
                                                                 ravyn::IOByteCount *length, ravyn::IOOptionBits) {
    *length = reinterpret_cast<IOBufferMemoryDescriptor *>(d)->size;
    return reinterpret_cast<uint64_t>(reinterpret_cast<IOBufferMemoryDescriptor *>(d)->data);
}
void *kpi_IOBufferMemoryDescriptor_getBytesNoCopy(ravyn::IOBufferMemoryDescriptor *d) { return d->data; }

ravyn::IOLock *kpi_IOLockAlloc(void) {
    static IOLock lock;
    return &lock;
}
void kpi_IOLockLock(ravyn::IOLock *l) {
    if (l->held) finish("FAIL deadlock");
    l->held = true;
}
void kpi_IOLockUnlock(ravyn::IOLock *l) {
    if (!l->held) finish("FAIL unlock");
    l->held = false;
}

void kpi_IOSleep(unsigned int ms) {
    for (const uint64_t end = micros() + ms * 1000u; micros() < end;) {}
    if (!kpi_IOLockAlloc()->held) stack();
}
void *kpi_IOCreateThread(ravyn::IOThreadFunc fn, void *arg) {
    fn(arg);
    finish("FAIL the driver gave up");
}
void *kpi_current_thread(void) { return nullptr; }
int kpi_thread_policy_set(void *, uint32_t, const uint32_t *, uint32_t) { return 0; }
void kpi_clock_get_uptime(uint64_t *t) { *t = micros() * 1000u; }
void kpi_absolutetime_to_nanoseconds(uint64_t t, uint64_t *ns) { *ns = t; }
void kpi_nanoseconds_to_absolutetime(uint64_t ns, uint64_t *t) { *t = ns; }

errno_t kpi_ifnet_allocate(const ifnet_init_params *init, ifnet_t *out) {
    g_if.init = *init;
    *out = &g_if;
    return 0;
}
errno_t kpi_ifnet_attach(ifnet_t, const sockaddr_dl *a) {
    for (uint32_t i = 0; i < 6u; ++i) g_mac[i] = static_cast<uint8_t>(a->sdl_data[i]);
    if (g_mac[0] != 0x02u || g_mac[5] != 0x54u || a->sdl_alen != 6u) finish("FAIL MAC address");
    g_attached = true;
    return 0;
}
errno_t kpi_ifnet_event(ifnet_t, void *event) {
    const auto *e = static_cast<const uint32_t *>(event);
    if (e[0] != 48u || e[1] != 1u || e[2] != 1u || e[3] != 2u) finish("FAIL event", e[0]);
    g_link = e[5] == 13u;
    ++g_events;
    return 0;
}
uint16_t kpi_ifnet_flags(ifnet_t i) { return i->flags; }
errno_t kpi_ifnet_set_flags(ifnet_t i, uint16_t flags, uint16_t mask) {
    i->flags = static_cast<uint16_t>((i->flags & ~mask) | (flags & mask));
    return 0;
}
errno_t kpi_ifnet_set_mtu(ifnet_t, uint32_t) { return 0; }
errno_t kpi_ifnet_set_addrlen(ifnet_t, uint8_t) { return 0; }
errno_t kpi_ifnet_set_hdrlen(ifnet_t, uint8_t) { return 0; }
errno_t kpi_ifnet_set_baudrate(ifnet_t, uint64_t) { return 0; }
errno_t kpi_ifnet_stat_increment_out(ifnet_t, uint64_t, uint64_t, uint64_t errors) {
    if (errors) finish("FAIL transmit error");
    return 0;
}
void kpi_bpfattach(ifnet_t, uint32_t, uint32_t) {}
void kpi_bpf_tap_in(ifnet_t, uint32_t, mbuf_t, void *, size_t) { ++g_taps_in; }
void kpi_bpf_tap_out(ifnet_t, uint32_t, mbuf_t, void *, size_t) { ++g_taps_out; }
errno_t kpi_ether_demux(ifnet_t, mbuf_t, char *, protocol_family_t *) { return 0; }
errno_t kpi_ether_frameout(ifnet_t, mbuf_t *, const sockaddr *, const char *, const char *, uint32_t *, uint32_t *) { return 0; }
errno_t kpi_ether_add_proto(ifnet_t, protocol_family_t, const void *, uint32_t) { return 0; }
errno_t kpi_ether_del_proto(ifnet_t, protocol_family_t) { return 0; }
errno_t kpi_ether_check_multi(ifnet_t, const sockaddr *) { return 0; }
errno_t kpi_ether_ioctl(ifnet_t, uint32_t, void *) { return 102; }

errno_t kpi_mbuf_allocpacket(mbuf_how_t, size_t size, unsigned int *, mbuf_t *out) {
    if (size > i210::kBufSize) finish("FAIL mbuf size");
    *out = new_mbuf();
    return *out ? 0 : 12;
}
void kpi_mbuf_freem(mbuf_t m) {
    for (mbuf *next; m; m = next) {
        next = m->next;
        if (!m->used) finish("FAIL double free");
        m->used = false;
        --g_mbufs_used;
    }
}
void *kpi_mbuf_data(mbuf_t m) { return m->data; }
errno_t kpi_mbuf_setdata(mbuf_t m, void *data, size_t length) {
    auto *p = static_cast<uint8_t *>(data);
    if (p < m->room || p + length > m->room + sizeof(m->room)) finish("FAIL mbuf_setdata");
    m->data = p;
    m->length = length;
    return 0;
}
size_t kpi_mbuf_pkthdr_len(const mbuf_t m) { return m->packet; }
void kpi_mbuf_pkthdr_setlen(mbuf_t m, size_t length) { m->packet = length; }
errno_t kpi_mbuf_pkthdr_setrcvif(mbuf_t, ifnet_t) { return 0; }
void kpi_mbuf_pkthdr_setheader(mbuf_t m, void *header) { m->header = static_cast<uint8_t *>(header); }
errno_t kpi_mbuf_setnextpkt(mbuf_t m, mbuf_t next) {
    m->next_packet = next;
    return 0;
}
errno_t kpi_mbuf_copydata(const mbuf_t m, size_t, size_t length, void *out) {
    auto *to = static_cast<uint8_t *>(out);
    for (const mbuf *b = m; b; b = b->next) {
        memcpy(to, b->data, b->length);
        to += b->length;
    }
    if (static_cast<size_t>(to - static_cast<uint8_t *>(out)) != length) finish("FAIL mbuf_copydata");
    return 0;
}

errno_t kpi_ifnet_input_extended(ifnet_t, mbuf_t first, mbuf_t last, const ifnet_stat_increment_param *stats) {
    uint32_t n = 0;
    for (mbuf *m = first, *next; m; m = next, ++n) {
        next = m->next_packet;
        if (!next && m != last) finish("FAIL packet list");
        const uint8_t *f = m->header, *p = m->data;
        uint32_t number = 0;
        for (uint32_t i = 4; i-- > 0u;) number = number << 8 | p[i];
        if (p != f + 14 || (reinterpret_cast<uintptr_t>(p) & 3u) != 0u) finish("FAIL header", number);
        if (f[5] != g_mac[5] || f[12] != 0x88u || number != g_seen) finish("FAIL frame", number);
        if (m->length != length_of(number) - 14u || m->packet != m->length) finish("FAIL length", number);
        for (uint32_t i = 18; i < length_of(number); ++i)
            if (p[i - 14u] != static_cast<uint8_t>(~pattern(number, i))) finish("FAIL data", number);
        ++g_seen;
        kpi_mbuf_freem(m);
    }
    if (n != stats->packets_in || stats->errors_in || stats->dropped) finish("FAIL counters", n);
    g_progress = micros();
    stack();
    return 0;
}

} // extern "C"

extern "C" [[noreturn]] void test_main() {
    g_cfg = open_igb();
    for (uint32_t i = 0; i < 64u; ++i) g_card_page[i] = reg(g_cfg + 4u * i);
    for (uint32_t c = g_card_page[13] & 0xFCu; c; c = g_card_page[c / 4u] >> 8 & 0xFCu)
        if ((g_card_page[c / 4u] & 0xFFu) == 0x10u) g_card_page[c / 4u + 2u] |= 0x0810u; /* No Snoop, relaxed ordering */
    reg(g_cfg + 4u) = 6u; /* the driver writes only the copy above */
    g_bridge_page[0] = 0xE1011DEFu;
    g_bridge_page[1] = 0x00100101u;
    g_bridge_page[3] = 0x00010000u;
    altra_start_i210();
    finish("FAIL no thread");
}
