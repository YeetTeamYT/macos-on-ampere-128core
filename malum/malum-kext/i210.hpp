// SPDX-License-Identifier: MIT
#pragma once
/* The Intel I210's hardware side: reset, one receive and one transmit ring, link. No kernel calls, so
 * tests/test_i210.py runs this same code against QEMU's igb card and against a model.
 *
 * Polled: every interrupt stays masked, since none from PCIe reaches XNU here (docs/HARDWARE.md, question 8).
 * Frames are copied to and from fixed buffers. At 1 Gbit/s that is little work, and no mbuf waits for the card.
 *
 * Register and descriptor facts are from FreeBSD's sys/dev/e1000 (Intel's shared code, BSD-3-Clause): e1000_regs.h,
 * e1000_defines.h, e1000_82575.h, e1000_82575.c and e1000_i210.c. The code is new. */

#include <stddef.h>
#include <stdint.h>

namespace ravyn::i210 {

#ifdef I210_TEST_82576 /* QEMU's igb card, for tests/test_i210.py: another ID, and another PHY's page register */
inline constexpr uint32_t kId = 0x10C98086u, kPhyPage = 31u;
#else
inline constexpr uint32_t kId = 0x15338086u, kPhyPage = 22u; /* I210 copper with flash, the only one handled */
#endif
inline constexpr uint32_t kRegsSize = 0x20000u;   /* BAR 0 */
inline constexpr uint32_t kRing = 1024u;          /* descriptors each way: 12 ms of full-size frames */
inline constexpr uint32_t kBufSize = 2048u;
inline constexpr uint32_t kFrameMin = 14u, kFrameMax = 1514u; /* without the CRC, or a VLAN tag's 4 bytes */

/* Registers. Queue 0's are at the 82575's addresses, which the I210 keeps. */
inline constexpr uint32_t kCtrl = 0x0000u, kStatus = 0x0008u, kEecd = 0x0010u, kCtrlExt = 0x0018u, kMdic = 0x0020u;
inline constexpr uint32_t kIcr = 0x00C0u, kImc = 0x00D8u, kRctl = 0x0100u, kTctl = 0x0400u, kEemngctl = 0x1010u;
inline constexpr uint32_t kEimc = 0x1528u;
inline constexpr uint32_t kRdbal = 0x2800u, kRdbah = 0x2804u, kRdlen = 0x2808u, kSrrctl = 0x280Cu, kRdh = 0x2810u;
inline constexpr uint32_t kRdt = 0x2818u, kRxdctl = 0x2828u;
inline constexpr uint32_t kTdbal = 0x3800u, kTdbah = 0x3804u, kTdlen = 0x3808u, kTdh = 0x3810u, kTdt = 0x3818u;
inline constexpr uint32_t kTxdctl = 0x3828u;
inline constexpr uint32_t kMpc = 0x4010u; /* frames dropped for want of descriptors; reading clears it */
inline constexpr uint32_t kRxcsum = 0x5000u, kRal0 = 0x5400u, kRah0 = 0x5404u, kMrqc = 0x5818u;
inline constexpr uint32_t kSwsm = 0x5B50u, kSwFwSync = 0x5B5Cu;

inline constexpr uint32_t kCtrlMasterDisable = 1u << 2, kCtrlSetLinkUp = 1u << 6, kCtrlForceSpeed = 1u << 11;
inline constexpr uint32_t kCtrlForceDuplex = 1u << 12, kCtrlReset = 1u << 26;
inline constexpr uint32_t kStatusFull = 1u << 0, kStatusLinkUp = 1u << 1, kStatusMaster = 1u << 19;
inline constexpr uint32_t kEecdAutoReadDone = 1u << 9;
inline constexpr uint32_t kCtrlExtLinkMode = 3u << 22, kCtrlExtDriverLoaded = 1u << 28;
inline constexpr uint32_t kEemngctlDone = 1u << 18;
inline constexpr uint32_t kMdicWrite = 1u << 26, kMdicRead = 2u << 26, kMdicReady = 1u << 28, kMdicError = 1u << 30;
inline constexpr uint32_t kRctlEnable = 1u << 1, kRctlUnicastAll = 1u << 3, kRctlMulticastAll = 1u << 4;
inline constexpr uint32_t kRctlBroadcast = 1u << 15, kRctlStripCrc = 1u << 26;
/* transmit on, pad short frames, collision threshold 15 and distance 63, retry late collisions */
inline constexpr uint32_t kTctlPad = 1u << 3, kTctlOn = (1u << 1) | kTctlPad | (15u << 4) | (63u << 12) | (1u << 24);
inline constexpr uint32_t kSrrctlOneBuffer = 1u << 25;
inline constexpr uint32_t kQueueEnable = 1u << 25;
inline constexpr uint32_t kRahValid = 1u << 31;
inline constexpr uint32_t kSwsmSmbi = 1u << 0, kSwsmSwesmbi = 1u << 1;
inline constexpr uint32_t kSyncPhy = 1u << 1; /* ours; the firmware's bit is 16 higher */

/* PHY, page 0 (IEEE 802.3 clause 22) */
inline constexpr uint32_t kPhyAddress = 1u, kPhyControl = 0u, kPhyId1 = 2u, kPhyId2 = 3u, kPhyAdvertise = 4u;
inline constexpr uint32_t kPhyGigabit = 9u;

/* Advanced descriptors, one buffer per frame */
struct Desc {
    volatile uint64_t lo; /* buffer address; on receive the card overwrites it */
    volatile uint64_t hi;
};
static_assert(sizeof(Desc) == 16u);
inline constexpr uint64_t kRxDone = 1u << 0, kRxEnd = 1u << 1, kRxError = 1u << 31; /* length in bits 32-47 */
inline constexpr uint64_t kTxDone = 1ull << 32;                                     /* payload length from bit 46 */
/* advanced data descriptor, end of packet, insert the CRC, report when done */
inline constexpr uint64_t kTxCommand = 0x00300000u | 1u << 24 | 1u << 25 | 1u << 27 | 1u << 29;

inline constexpr size_t kRingBytes = kRing * sizeof(Desc);
inline constexpr size_t kBufBytes = static_cast<size_t>(kRing) * kBufSize;

/* Physically contiguous memory, cached and coherent with the card's DMA */
struct Area {
    uint8_t *va;
    uint64_t pa;
};
struct Memory {
    Area rx_ring, tx_ring, rx_bufs, tx_bufs;
};

struct Link {
    bool up, full;
    uint32_t mbps;
    bool operator==(const Link &) const = default;
};

inline void dma_read_barrier() {
#if defined(__aarch64__)
    __asm__ volatile("dmb oshld" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
#endif
}

/* Io: uint32_t rd(reg), void wr(reg, value) ordered after earlier memory writes, void sleep_ms(n), void delay_us(n) */
template <typename Io> class Nic {
  public:
    Io io;
    uint32_t rx_errors = 0;
    uint32_t phy_id = 0;

    void init(const Io &registers, const Memory &memory) {
        io = registers;
        mem_ = memory;
        rx_ = reinterpret_cast<Desc *>(memory.rx_ring.va);
        tx_ = reinterpret_cast<Desc *>(memory.tx_ring.va);
    }

    bool gone() { return io.rd(kStatus) == ~0u; }

    /* Resets the MAC and starts both rings; frames in flight are lost. The PHY keeps its state, and the board
     * management firmware its own. Returns what failed, or null. */
    const char *start(bool promiscuous) {
        if (gone()) return "the card does not answer";
        mask_interrupts();
        io.wr(kRctl, 0u);
        io.wr(kTctl, kTctlPad);
        /* let DMA in progress end first, so the reset can't cut off a PCIe request */
        io.wr(kCtrl, io.rd(kCtrl) | kCtrlMasterDisable);
        (void)wait(100u, [&] { return (io.rd(kStatus) & kStatusMaster) == 0u; });
        io.wr(kCtrl, io.rd(kCtrl) | kCtrlReset);
        io.sleep_ms(10u);
        if (!wait(100u, [&] { return (io.rd(kCtrl) & kCtrlReset) == 0u; })) return "reset did not finish";
        /* the settings and the MAC address come from the flash; FreeBSD too goes on if either never says it is done */
        (void)wait(100u, [&] { return (io.rd(kEecd) & kEecdAutoReadDone) != 0u; });
        (void)wait(100u, [&] { return (io.rd(kEemngctl) & kEemngctlDone) != 0u; });
        mask_interrupts();
        if ((io.rd(kCtrlExt) & kCtrlExtLinkMode) != 0u) return "not in copper mode";
        if ((io.rd(kRah0) & kRahValid) == 0u) return "no MAC address in the flash";
        io.wr(kCtrlExt, io.rd(kCtrlExt) | kCtrlExtDriverLoaded);
        /* the MAC follows the speed the PHY negotiates */
        io.wr(kCtrl, (io.rd(kCtrl) | kCtrlSetLinkUp) & ~(kCtrlMasterDisable | kCtrlForceSpeed | kCtrlForceDuplex));

        for (uint32_t i = 0; i < kRing; ++i) {
            arm(i);
            tx_[i].lo = 0u;
            tx_[i].hi = kTxDone; /* free */
        }
        rx_next_ = tx_next_ = 0u;
        rx_partial_ = false;
        stuck_head_ = kRing;
        io.wr(kMrqc, 0u);   /* everything to queue 0 */
        io.wr(kRxcsum, 0u); /* no checksum offload */
        io.wr(kSrrctl, kSrrctlOneBuffer | kBufSize / 1024u);
        set_ring(kRdbal, mem_.rx_ring.pa);
        set_ring(kTdbal, mem_.tx_ring.pa);
        /* prefetch below 8 descriptors, write each one back as soon as it is done */
        io.wr(kRxdctl, kQueueEnable | 1u << 16 | 8u << 8 | 8u);
        io.wr(kTxdctl, kQueueEnable | 1u << 16 | 1u << 8 | 8u);
        if (!wait(20u, [&] { return (io.rd(kRxdctl) & io.rd(kTxdctl) & kQueueEnable) != 0u; }))
            return "the queues did not start";
        io.wr(kTctl, kTctlOn);
        listen(true, promiscuous);
        io.wr(kRdt, kRing - 1u); /* only once the queue is on */
        return nullptr;
    }

    /* Which frames to take: our address, broadcast and all multicast, or everything */
    void listen(bool on, bool promiscuous) {
        io.wr(kRctl, !on ? 0u : kRctlEnable | kRctlMulticastAll | kRctlBroadcast | kRctlStripCrc |
                                    (promiscuous ? kRctlUnicastAll : 0u));
    }

    /* Powers the PHY up and negotiates 10, 100 or 1000 Mbit/s, without pause frames */
    const char *start_phy() {
        if (!lock_phy()) return "the PHY is locked by firmware";
        uint16_t id1 = 0, id2 = 0;
        const bool ok = phy_write(kPhyPage, 0u) && phy_read(kPhyId1, &id1) && phy_read(kPhyId2, &id2) &&
                        phy_write(kPhyAdvertise, 0x01E1u) && phy_write(kPhyGigabit, 0x0200u) &&
                        phy_write(kPhyControl, 0x1200u);
        unlock_phy();
        phy_id = static_cast<uint32_t>(id1) << 16 | id2;
        return ok ? nullptr : "the PHY does not answer";
    }

    void mac(uint8_t out[6]) {
        const uint32_t lo = io.rd(kRal0), hi = io.rd(kRah0);
        for (uint32_t i = 0; i < 4u; ++i) out[i] = static_cast<uint8_t>(lo >> (8u * i));
        out[4] = static_cast<uint8_t>(hi);
        out[5] = static_cast<uint8_t>(hi >> 8);
    }

    Link link() {
        const uint32_t s = io.rd(kStatus);
        if (s == ~0u || (s & kStatusLinkUp) == 0u) return {false, false, 0u};
        const uint32_t speed = s >> 6 & 3u;
        return {true, (s & kStatusFull) != 0u, speed == 0u ? 10u : speed == 1u ? 100u : 1000u};
    }

    /* Passes up to budget received frames to take(const uint8_t *frame, uint32_t length), which copies them. Returns
     * the number of descriptors used, bad frames included. */
    template <typename Take> uint32_t receive(uint32_t budget, Take &&take) {
        uint32_t n = 0;
        for (; n < budget; ++n) {
            const uint64_t hi = rx_[rx_next_].hi;
            if ((hi & kRxDone) == 0u) break;
            dma_read_barrier(); /* the frame was written before its descriptor */
            const auto length = static_cast<uint32_t>(hi >> 32 & 0xFFFFu);
            const bool whole = (hi & kRxEnd) != 0u && !rx_partial_; /* a frame needs only one buffer */
            rx_partial_ = (hi & kRxEnd) == 0u;
            if (whole && (hi & kRxError) == 0u && length >= kFrameMin && length <= kFrameMax + 4u)
                take(static_cast<const uint8_t *>(mem_.rx_bufs.va + static_cast<size_t>(rx_next_) * kBufSize), length);
            else
                ++rx_errors;
            arm(rx_next_);
            const uint32_t used = rx_next_;
            rx_next_ = (rx_next_ + 1u) % kRing;
            if (n % 64u == 63u) io.wr(kRdt, used);
        }
        if (n % 64u != 0u) io.wr(kRdt, (rx_next_ + kRing - 1u) % kRing);
        return n;
    }

    /* A buffer for the next frame, or null while the ring is full. One slot stays empty: head equal to tail means
     * nothing to send. */
    uint8_t *reserve() {
        if ((tx_[(tx_next_ + 1u) % kRing].hi & kTxDone) == 0u) return nullptr;
        dma_read_barrier();
        return mem_.tx_bufs.va + static_cast<size_t>(tx_next_) * kBufSize;
    }

    /* Sends the frame written to the buffer reserve() gave */
    void send(uint32_t length) {
        Desc &d = tx_[tx_next_];
        d.lo = mem_.tx_bufs.pa + static_cast<uint64_t>(tx_next_) * kBufSize;
        d.hi = kTxCommand | length | static_cast<uint64_t>(length) << 46;
        tx_next_ = (tx_next_ + 1u) % kRing;
        io.wr(kTdt, tx_next_);
    }

    /* Call at intervals much longer than a frame while the link is up: true when frames are queued and the card has
     * not taken one since the last call. */
    bool stuck() {
        const uint32_t head = io.rd(kTdh);
        const bool same = head != tx_next_ && head == stuck_head_;
        stuck_head_ = head != tx_next_ ? head : kRing;
        return same;
    }

    uint32_t missed() { return io.rd(kMpc); }

  private:
    Memory mem_{};
    Desc *rx_ = nullptr, *tx_ = nullptr;
    uint32_t rx_next_ = 0, tx_next_ = 0, stuck_head_ = kRing;
    bool rx_partial_ = false;

    template <typename Ready> bool wait(uint32_t ms, Ready &&ready) {
        for (uint32_t i = 0; i < ms; ++i) {
            if (ready()) return true;
            io.sleep_ms(1u);
        }
        return ready();
    }

    void mask_interrupts() {
        io.wr(kImc, ~0u);
        io.wr(kEimc, ~0u);
        (void)io.rd(kIcr);
    }

    void arm(uint32_t i) {
        rx_[i].lo = mem_.rx_bufs.pa + static_cast<uint64_t>(i) * kBufSize;
        rx_[i].hi = 0u;
    }

    /* The transmit ring's registers have the receive ring's layout. */
    void set_ring(uint32_t bal, uint64_t pa) {
        io.wr(bal, static_cast<uint32_t>(pa));
        io.wr(bal + 4u, static_cast<uint32_t>(pa >> 32));
        io.wr(bal + 8u, static_cast<uint32_t>(kRingBytes));
        io.wr(bal + (kRdh - kRdbal), 0u);
        io.wr(bal + (kRdt - kRdbal), 0u);
    }

    /* The PHY is shared with the card's management firmware: SWSM guards SW_FW_SYNC, which guards the PHY. */
    bool lock_registers() {
        bool ok = false;
        for (uint32_t i = 0; i < 2000u && !(ok = (io.rd(kSwsm) & kSwsmSmbi) == 0u); ++i) io.delay_us(50u);
        if (!ok) { /* left behind by an earlier driver; FreeBSD clears it too. Reading it above took it again. */
            unlock_registers();
            if ((io.rd(kSwsm) & kSwsmSmbi) != 0u) return false;
        }
        for (uint32_t i = 0; i < 2000u; ++i, io.delay_us(50u)) {
            io.wr(kSwsm, io.rd(kSwsm) | kSwsmSwesmbi);
            if ((io.rd(kSwsm) & kSwsmSwesmbi) != 0u) return true;
        }
        unlock_registers();
        return false;
    }

    void unlock_registers() { io.wr(kSwsm, io.rd(kSwsm) & ~(kSwsmSmbi | kSwsmSwesmbi)); }

    bool lock_phy() {
        for (uint32_t i = 0; i < 200u; ++i, io.sleep_ms(5u)) {
            if (!lock_registers()) return false;
            const uint32_t sync = io.rd(kSwFwSync);
            const bool available = (sync & (kSyncPhy | kSyncPhy << 16)) == 0u;
            if (available) io.wr(kSwFwSync, sync | kSyncPhy);
            unlock_registers();
            if (available) return true;
        }
        return false;
    }

    void unlock_phy() {
        if (!lock_registers()) return;
        io.wr(kSwFwSync, io.rd(kSwFwSync) & ~kSyncPhy);
        unlock_registers();
    }

    bool mdio(uint32_t command, uint32_t reg, uint32_t *result) {
        io.wr(kMdic, command | kPhyAddress << 21 | reg << 16);
        for (uint32_t i = 0; i < 2000u; ++i) {
            io.delay_us(50u);
            *result = io.rd(kMdic);
            if ((*result & kMdicReady) != 0u) return *result != ~0u && (*result & kMdicError) == 0u;
        }
        return false;
    }

    bool phy_read(uint32_t reg, uint16_t *value) {
        uint32_t r = 0;
        const bool ok = mdio(kMdicRead, reg, &r);
        *value = static_cast<uint16_t>(r);
        return ok;
    }

    bool phy_write(uint32_t reg, uint16_t value) {
        uint32_t r = 0;
        return mdio(kMdicWrite | value, reg, &r);
    }
};

} // namespace ravyn::i210
