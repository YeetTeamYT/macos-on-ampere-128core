// SPDX-License-Identifier: MIT
/* Bare-metal program for QEMU's arm64 virt machine: malum-kext/i210.hpp on QEMU's igb card (an 82576, whose reset,
 * rings, descriptors and PHY access the I210 shares). test_i210.py is the other end of the wire. */
#include "i210_virt.hpp"

namespace {

struct Io {
    uint32_t rd(uint32_t r) const {
        const uint32_t v = reg(kWindow + r);
        __asm__ volatile("dmb ld" ::: "memory");
        return v;
    }
    void wr(uint32_t r, uint32_t v) const {
        __asm__ volatile("dmb st" ::: "memory");
        reg(kWindow + r) = v;
    }
    void delay_us(uint32_t us) const {
        for (const uint64_t end = micros() + us; micros() < end;) {}
    }
    void sleep_ms(uint32_t ms) const { delay_us(ms * 1000u); }
};

alignas(4096) uint8_t g_rx_ring[i210::kRingBytes], g_tx_ring[i210::kRingBytes];
alignas(4096) uint8_t g_rx_bufs[i210::kBufBytes], g_tx_bufs[i210::kBufBytes];
i210::Nic<Io> g_nic;
uint8_t g_mac[6];

i210::Area area(uint8_t *p) { return {p, reinterpret_cast<uint64_t>(p)}; }

uint8_t pattern(uint32_t number, uint32_t at) { return static_cast<uint8_t>(number * 7u + at); }
uint32_t length_of(uint32_t number) { return 60u + number * 37u % (i210::kFrameMax - 59u); }

/* Frame: destination, source, type 0x88B5 (local experiments), number, pattern */
void transmit(uint32_t number) {
    uint8_t *b = g_nic.reserve();
    if (!b) finish("FAIL transmit ring full at", number);
    const uint32_t length = length_of(number);
    for (uint32_t i = 0; i < 6u; ++i) b[i] = 0x02u, b[6u + i] = g_mac[i];
    b[12] = 0x88u, b[13] = 0xB5u;
    for (uint32_t i = 0; i < 4u; ++i) b[14u + i] = static_cast<uint8_t>(number >> (8u * i));
    for (uint32_t i = 18; i < length; ++i) b[i] = pattern(number, i);
    g_nic.send(length);
}

/* Sends count frames with at most window unanswered; the peer returns each, its pattern inverted, in order. */
void echo(uint32_t first, uint32_t count, uint32_t window) {
    uint32_t sent = 0, seen = 0;
    uint64_t progress = micros();
    while (seen < count) {
        while (sent < count && sent - seen < window) transmit(first + sent++);
        const uint32_t n = g_nic.receive(128u, [&](const uint8_t *f, uint32_t length) {
            uint32_t number = 0;
            for (uint32_t i = 4; i-- > 0u;) number = number << 8 | f[14u + i];
            if (f[0] != g_mac[0] || f[5] != g_mac[5]) finish("FAIL another host's frame", number);
            if (number != first + seen) finish("FAIL out of order", number);
            if (length != length_of(number)) finish("FAIL length", length);
            for (uint32_t i = 18; i < length; ++i)
                if (f[i] != static_cast<uint8_t>(~pattern(number, i))) finish("FAIL data", number);
            ++seen;
        });
        if (n != 0u) progress = micros();
        if (micros() - progress > 5000000u) finish("FAIL no answer after", seen);
    }
}

void check(const char *failed) {
    if (failed) {
        print(failed);
        finish(": FAIL, STATUS", g_nic.io.rd(i210::kStatus));
    }
}

void await_link() {
    for (uint32_t i = 0; !g_nic.link().up; ++i) {
        if (i == 5000u) finish("FAIL no link");
        g_nic.io.sleep_ms(1u);
    }
}

} // namespace

extern "C" [[noreturn]] void test_main() {
    reg(open_igb() + 4u) = 6u;
    g_nic.init(Io{}, {area(g_rx_ring), area(g_tx_ring), area(g_rx_bufs), area(g_tx_bufs)});
    check(g_nic.start(false));
    check(g_nic.start_phy());
    if (g_nic.phy_id == 0u || g_nic.phy_id == ~0u) finish("FAIL PHY id", g_nic.phy_id);
    if (g_nic.io.rd(i210::kSwFwSync) & i210::kSyncPhy) finish("FAIL PHY still locked");
    g_nic.mac(g_mac);
    await_link();
    if (g_nic.link().mbps != 1000u || !g_nic.link().full) finish("FAIL speed", g_nic.link().mbps);

    echo(0u, 2500u, 32u); /* both rings go round twice */
    if (g_nic.stuck() || g_nic.stuck()) finish("FAIL stuck while idle");

    /* a reset in the middle of traffic, as after a stall */
    for (uint32_t i = 0; i < 20u; ++i) transmit(0xFFFFFFFFu); /* the peer ignores these */
    check(g_nic.start(false));
    check(g_nic.start_phy());
    await_link();
    echo(2500u, 1500u, 32u);

    /* number 0x1000000: the peer answers to another address first, then to ours */
    echo(0x1000000u, 1u, 1u);
    g_nic.listen(true, true);
    transmit(0x1000001u); /* now both answers arrive */
    uint32_t others = 0, ours = 0;
    for (uint32_t i = 0; i < 2000u && others + ours < 2u; ++i, g_nic.io.sleep_ms(1u))
        (void)g_nic.receive(8u, [&](const uint8_t *f, uint32_t) { ++(f[5] == g_mac[5] ? ours : others); });
    if (others != 1u || ours != 1u) finish("FAIL promiscuous", others << 16 | ours);

    if (g_nic.rx_errors != 0u) finish("FAIL receive errors", g_nic.rx_errors);
    finish("PASS PHY", g_nic.phy_id);
}
