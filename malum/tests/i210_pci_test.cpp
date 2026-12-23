// SPDX-License-Identifier: MIT
/* The I210's config space for Apple's driver (malum-kext/i210_pci.hpp), probed the way a PCI bus driver does. */

#include <cstdio>
#include <cstdlib>
#include "i210_pci.hpp"

namespace {

#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); \
            std::exit(1); \
        } \
    } while (0)

/* PM at 0x40, MSI at 0x50, MSI-X at 0x70, PCI Express at 0xA0, as on the I210. */
struct Card {
    uint32_t dword[64] = {};
    int other_writes = 0;
    Card() {
        dword[0] = 0x15338086u;
        dword[1] = 0x00100007u;
        dword[2] = 0x02000003u;
        dword[3] = 0x00800010u;
        dword[4] = 0x11200000u;
        dword[6] = 0x00001001u;
        dword[7] = 0x11280000u;
        dword[11] = 0x15338086u;
        dword[12] = 0xFFF00000u;
        dword[13] = 0x40u;
        dword[15] = 0x0100u;
        dword[0x40 / 4] = 0xC8235001u;
        dword[0x50 / 4] = 0x01807005u;
        dword[0x70 / 4] = 0x8004A011u;
        dword[0xA0 / 4] = 0x00020010u;
    }
    uint32_t rd32(uint32_t reg) { return dword[reg / 4u]; }
    void wr32(uint32_t reg, uint32_t value) {
        if (reg == 4u) dword[1] = (dword[1] & 0xFFFF0000u) | (value & 0xFFFFu);
        else ++other_writes;
    }
    uint32_t command() const { return dword[1] & 0xFFFFu; }
};

} // namespace

int main() {
    Card card;
    ravyn::i210_pci::Function<Card> f;
    CHECK(!f.load(card, 0x11300000u));
    CHECK(f.load(card, 0x11200000u));
    CHECK(card.command() == 0x402u); /* INTx off, memory on, bus master off */
    CHECK(f.read(0u) == 0x15338086u && f.read(8u) == 0x02000003u && f.read(0x2Cu) == 0x15338086u);

    /* only PCI Express is left in the capability list */
    CHECK((f.read(0x34u) & 0xFFu) == 0xA0u && (f.read(0xA0u) & 0xFF00u) == 0u);
    CHECK(f.read(0x100u) == 0u);

    /* one BAR, of 1 MiB, which reads back its address after the size probe */
    for (uint32_t reg = 0x10u; reg <= 0x30u; reg += 4u) {
        if (reg == 0x28u || reg == 0x2Cu) continue;
        const uint32_t was = f.read(reg);
        f.write(card, reg, 4u, 0xFFFFFFFFu);
        CHECK(f.read(reg) == (reg == 0x10u ? 0xFFF00000u : 0u));
        f.write(card, reg, 4u, was);
        CHECK(f.read(reg) == (reg == 0x10u ? 0x11200000u : 0u));
    }

    /* Apple's driver turns bus mastering on and off with byte writes; memory decode never goes off on the card */
    f.write(card, 4u, 1u, 0x06u);
    CHECK((f.read(4u) & 0xFFFFu) == 0x0006u && card.command() == 0x406u);
    f.write(card, 4u, 1u, 0x02u);
    CHECK((f.read(4u) & 0xFFFFu) == 0x0002u && card.command() == 0x402u);
    f.write(card, 4u, 2u, 0x0000u);
    CHECK((f.read(4u) & 0xFFFFu) == 0x0000u && card.command() == 0x402u);
    f.write(card, 4u, 4u, 0xFFFFFFFFu);
    CHECK(f.read(4u) == 0x00100546u && card.command() == 0x406u);

    f.write(card, 0x3Cu, 1u, 0x96u);
    CHECK(f.read(0x3Cu) == 0x0196u);
    f.write(card, 0xA8u, 2u, 0xFFFFu); /* PCI Express DevCtl: ours to set */
    CHECK(f.read(0xA8u) == 0u);
    f.write(card, 0xFFCu, 4u, 1u);
    CHECK(card.other_writes == 0);
    std::puts("PASS");
}
