// SPDX-License-Identifier: MIT
/* malum-kext/i210.hpp against a small model of the card, for what QEMU's card can't do: faults, full rings, locks held
 * by firmware. Prints what failed and returns 1, or returns 0. */
#include "i210.hpp"

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

using namespace ravyn::i210;

struct Card {
    std::map<uint32_t, uint32_t> regs;
    bool gone = false, firmware_has_phy = false, smbi_left = false, phy_dead = false;
    uint32_t slept = 0;
    uint16_t phy[32] = {};

    void reset() {
        regs[kCtrl] = 0u;
        regs[kStatus] = kStatusFull | kStatusLinkUp | 2u << 6;
        regs[kEecd] = kEecdAutoReadDone;
        regs[kEemngctl] = kEemngctlDone;
        regs[kRal0] = 0x33221102u;
        regs[kRah0] = kRahValid | 0x5544u;
        regs[kRctl] = regs[kTctl] = regs[kRxdctl] = regs[kTxdctl] = 0u;
    }
};

struct Io {
    Card *c = nullptr;
    uint32_t rd(uint32_t r) {
        if (c->gone) return ~0u;
        if (r == kSwsm) { /* reading takes SMBI */
            const uint32_t v = c->regs[r] | (c->smbi_left ? kSwsmSmbi : 0u);
            c->regs[r] = v | kSwsmSmbi;
            return v;
        }
        if (r == kSwFwSync) return c->regs[r] | (c->firmware_has_phy ? kSyncPhy << 16 : 0u);
        return c->regs[r];
    }
    void wr(uint32_t r, uint32_t v) {
        if (r == kCtrl && (v & kCtrlReset)) return c->reset();
        if (r == kSwsm && !(v & kSwsmSmbi)) c->smbi_left = false;
        if (r == kMdic && !c->phy_dead) {
            uint16_t &p = c->phy[v >> 16 & 31u];
            if (v & kMdicWrite) p = static_cast<uint16_t>(v);
            v = (v & 0xFFFF0000u) | p | kMdicReady;
        }
        c->regs[r] = v;
    }
    void sleep_ms(uint32_t ms) { c->slept += ms; }
    void delay_us(uint32_t) {}
};

struct Setup {
    Card card;
    std::vector<uint8_t> rx_ring = std::vector<uint8_t>(kRingBytes), tx_ring = rx_ring, rx_bufs = std::vector<uint8_t>(kBufBytes),
                         tx_bufs = rx_bufs;
    Nic<Io> nic;
    Setup() {
        card.reset();
        const auto area = [](std::vector<uint8_t> &v) { return Area{v.data(), reinterpret_cast<uint64_t>(v.data())}; };
        nic.init(Io{&card}, {area(rx_ring), area(tx_ring), area(rx_bufs), area(tx_bufs)});
    }
    Desc *rx() { return reinterpret_cast<Desc *>(rx_ring.data()); }
    Desc *tx() { return reinterpret_cast<Desc *>(tx_ring.data()); }
    void arrive(uint32_t slot, uint32_t length, uint64_t status = kRxDone | kRxEnd) {
        rx()[slot].hi = static_cast<uint64_t>(length) << 32 | status;
    }
};

static int failures;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("line %d: %s\n", __LINE__, #x)))

int main() {
    const auto ignore = [](const uint8_t *, uint32_t) {};
    {
        Setup s;
        CHECK(s.nic.start(false) == nullptr);
        CHECK(s.card.regs[kRdt] == kRing - 1u && s.card.regs[kTdt] == 0u);
        CHECK((s.card.regs[kCtrl] & (kCtrlMasterDisable | kCtrlForceSpeed | kCtrlForceDuplex)) == 0u);
        CHECK(s.card.regs[kImc] == ~0u && s.card.regs[kEimc] == ~0u);
        uint8_t mac[6];
        s.nic.mac(mac);
        CHECK(std::memcmp(mac, "\x02\x11\x22\x33\x44\x55", 6) == 0);
        CHECK((s.nic.link() == Link{true, true, 1000u}));
        s.card.regs[kStatus] = kStatusLinkUp | 1u << 6;
        CHECK((s.nic.link() == Link{true, false, 100u}));

        /* the transmit ring holds one frame less than it has slots, and frees them in order */
        for (uint32_t i = 0; i < kRing - 1u; ++i) {
            uint8_t *b = s.nic.reserve();
            CHECK(b == s.tx_bufs.data() + static_cast<size_t>(i) * kBufSize);
            s.nic.send(kFrameMax);
        }
        CHECK(s.tx()[5].lo == reinterpret_cast<uint64_t>(s.tx_bufs.data()) + 5u * kBufSize);
        CHECK((s.tx()[5].hi & 0xFFFFu) == kFrameMax && s.tx()[5].hi >> 46 == kFrameMax);
        CHECK(s.nic.reserve() == nullptr);
        CHECK(s.card.regs[kTdt] == kRing - 1u);
        CHECK(!s.nic.stuck() && s.nic.stuck()); /* no progress between two calls */
        s.card.regs[kTdh] = 1u;
        CHECK(!s.nic.stuck());
        s.tx()[0].hi = s.tx()[0].hi | kTxDone;
        CHECK(s.nic.reserve() != nullptr);
        s.nic.send(60u);
        CHECK(s.card.regs[kTdt] == 0u && s.nic.reserve() == nullptr);
        CHECK(s.nic.start(false) == nullptr); /* a reset drops them all */
        CHECK(s.nic.reserve() == s.tx_bufs.data() && !s.nic.stuck() && !s.nic.stuck());
    }
    {
        Setup s;
        CHECK(s.nic.start(false) == nullptr);
        CHECK(s.nic.receive(128u, ignore) == 0u && s.card.regs[kRdt] == kRing - 1u);
        s.arrive(0u, 60u);
        s.arrive(1u, 60u, kRxDone | kRxEnd | kRxError);
        s.arrive(2u, 2048u, kRxDone); /* a frame in two buffers: both count as errors */
        s.arrive(3u, 100u);
        s.arrive(4u, 1519u); /* longer than a tagged frame */
        s.arrive(5u, 13u);
        s.arrive(6u, 1518u);
        std::vector<uint32_t> got;
        CHECK(s.nic.receive(128u, [&](const uint8_t *, uint32_t n) { got.push_back(n); }) == 7u);
        CHECK((got == std::vector<uint32_t>{60u, 1518u}) && s.nic.rx_errors == 5u);
        CHECK(s.card.regs[kRdt] == 6u && s.rx()[6].hi == 0u);
        CHECK(s.rx()[6].lo == reinterpret_cast<uint64_t>(s.rx_bufs.data()) + 6u * kBufSize);
        /* a full ring, taken in budgets, gives every slot back */
        for (uint32_t i = 0; i < kRing; ++i) s.arrive((7u + i) % kRing, 60u);
        uint32_t n = 0;
        while (const uint32_t k = s.nic.receive(128u, ignore)) n += k;
        CHECK(n == kRing && s.card.regs[kRdt] == 6u);
    }
    {
        Setup s;
        s.card.gone = true;
        CHECK(s.nic.start(false) != nullptr && s.nic.gone() && !s.nic.link().up);
    }
    {
        Setup s;
        s.card.smbi_left = true; /* an earlier driver died holding it */
        CHECK(s.nic.start_phy() == nullptr);
        CHECK(s.card.phy[kPhyControl] == 0x1200u && (s.card.regs[kSwFwSync] & kSyncPhy) == 0u);
        CHECK((s.card.regs[kSwsm] & (kSwsmSmbi | kSwsmSwesmbi)) == 0u);
    }
    {
        Setup s;
        s.card.firmware_has_phy = true;
        CHECK(s.nic.start_phy() != nullptr && s.card.phy[kPhyControl] == 0u && s.card.slept <= 1000u);
        CHECK((s.card.regs[kSwsm] & kSwsmSmbi) == 0u);
    }
    {
        Setup s;
        s.card.phy_dead = true;
        CHECK(s.nic.start_phy() != nullptr && (s.card.regs[kSwFwSync] & kSyncPhy) == 0u);
    }
    if (!failures) std::puts("PASS");
    return failures != 0;
}
