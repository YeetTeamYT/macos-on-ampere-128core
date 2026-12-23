// SPDX-License-Identifier: MIT
#pragma once
/* The I210's config space as macOS sees it: a copy, taken once. Only bus mastering, which Apple's driver turns on and
 * off, reaches the card.
 *
 * Left out of the copy: power management (IOPCIFamily could put the card to sleep, and no write reaches it), MSI and
 * MSI-X (nothing here would deliver them; the driver then takes the wired interrupt), the I/O and MSI-X BARs, the ROM
 * and the extended capabilities. Card needs rd32(reg) and wr32(reg, value). */

#include <stdint.h>

namespace malum::i210_pci {

constexpr uint32_t kBarMask = 0xFFF00000u; /* claims 1 MiB, so it and the USB controller fill the bridge's window */

template <class Card>
class Function {
  public:
    /* false if the card's BAR 0 isn't at bar */
    bool load(Card &card, uint32_t bar) {
        for (uint32_t i = 0; i < 64u; ++i) copy_[i] = card.rd32(4u * i);
        if ((copy_[4] & ~0xFu) != bar || (copy_[4] & 7u) != 0u || (bar & ~kBarMask) != 0u) return false;
        copy_[1] = (copy_[1] & 0xFFFF0000u) | 2u; /* memory decode on, bus master off until the driver asks */
        copy_[3] &= ~0x00800000u;                 /* one function */
        for (uint32_t i = 5u; i <= 9u; ++i) copy_[i] = 0u;
        copy_[12] = 0u;
        copy_[15] = 0x01FFu; /* INTA, line unknown */
        hide_capabilities();
        forward(card);
        return true;
    }

    uint32_t read(uint32_t reg) const { return reg < 0x100u ? copy_[reg / 4u] : 0u; }

    /* width bytes, in value's low bytes, at reg */
    void write(Card &card, uint32_t reg, uint32_t width, uint32_t value) {
        if (reg >= 0x100u) return;
        uint32_t writable = reg / 4u == 1u ? 0x0546u : reg / 4u == 4u ? kBarMask : reg / 4u == 15u ? 0xFFu : 0u;
        const uint32_t shift = 8u * (reg & 3u);
        writable &= (width == 4u ? 0xFFFFFFFFu : (1u << (8u * width)) - 1u) << shift;
        if (writable == 0u) return;
        copy_[reg / 4u] = (copy_[reg / 4u] & ~writable) | ((value << shift) & writable);
        if (reg / 4u == 1u) forward(card);
    }

  private:
    uint32_t copy_[64];

    /* The upper half of the register is write-1-to-clear status. INTx stays off: the interrupt is raised by hand. */
    void forward(Card &card) { card.wr32(4u, 1u << 10 | 2u | (copy_[1] & 4u)); }

    uint32_t byte_at(uint32_t off) const { return copy_[off / 4u] >> (8u * (off & 3u)) & 0xFFu; }

    void hide_capabilities() {
        uint32_t link = 0x34u;
        for (int i = 0; i < 48; ++i) {
            const uint32_t cap = byte_at(link) & 0xFCu;
            if (cap < 0x40u) return;
            const uint32_t id = byte_at(cap);
            if (id == 0x01u || id == 0x05u || id == 0x11u) {
                const uint32_t shift = 8u * (link & 3u);
                copy_[link / 4u] = (copy_[link / 4u] & ~(0xFFu << shift)) | byte_at(cap + 1u) << shift;
            } else {
                link = cap + 1u;
            }
        }
    }
};

} // namespace malum::i210_pci
