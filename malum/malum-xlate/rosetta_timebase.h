/* SPDX-License-Identifier: MIT */
/* Rosetta 2 (26B131) requires a 24 MHz counter: its runtime compares CNTFRQ_EL0 with 24000000 and turns ticks into
 * nanoseconds with ticks * 125 / 3. The second routine is also in oahd-helper, which translates programs, and about
 * every 128 MB in the translated shared cache. rosetta_timebase_fix() puts another frequency into a 16 KB page of these
 * files. The places are recognized by their file offsets and the instructions around them. */
#ifndef ROSETTA_TIMEBASE_H
#define ROSETTA_TIMEBASE_H
#include <stdint.h>

#define ROSETTA_MOV_W9(imm) (0x52800009u | ((uint32_t)(imm) << 5))
#define ROSETTA_MOVK_W9_HI(imm) (0x72a00009u | ((uint32_t)(imm) << 5))
#define ROSETTA_MOV_X23(imm) (0xd2800017u | ((uint32_t)(imm) << 5))
#define ROSETTA_CHECK 0x5880u /* the frequency check, in the runtime */

/* File offsets of the instruction that loads 125. No 16 KB page has two. */
static const uint32_t rosetta_scale[] = {
    0x21364u, /* runtime */
    0xde5cu,  /* oahd-helper */
    /* aot_shared_cache.0 */
    0x068c1364u, 0x0e892450u, 0x155b10d4u, 0x1d267c38u, 0x250d750cu, 0x2cd3e370u, 0x34557e04u, 0x3bff2888u,
    /* aot_shared_cache.1 */
    0x090f9364u, 0x0ea43608u, 0x15b4636cu, 0x1d6adcb8u, 0x25474184u, 0x2d04a620u, 0x350317a4u, 0x3c4744e0u,
    0x440735b4u, 0x4b4fc7a0u, 0x5257ecccu,
    /* aot_shared_cache.2 */
    0x09229364u, 0x11145538u, 0x190fc894u, 0x1ed41c70u, 0x269ffc6cu, 0x2e79f788u, 0x36303e94u, 0x3e2fcb60u,
    0x4556dbecu, 0x4cf37ec8u, 0x53b5c274u,
    /* aot_shared_cache.3 */
    0x082f9364u, 0x0fd4b288u, 0x17273f1cu, 0x1ecfc168u, 0x2684f554u, 0x2e3a09c0u, 0x3635cd1cu, 0x3da39ad8u,
    0x45a22604u, 0x4d748ca0u,
    /* aot_shared_cache.4 */
    0x08439364u, 0x1030e648u, 0x18300164u, 0x201a9718u, 0x27a20744u, 0x2f1a3b78u, 0x370cafbcu, 0x3ece2fe0u,
    0x46bda1bcu,
    /* aot_shared_cache.5 */
    0x09209364u, 0x0ff00318u, 0x17db5d14u, 0x1d09ef10u, 0x2448e9b4u, 0x2c21f578u, 0x34121f24u, 0x3b100c58u,
    0x42d915c4u, 0x4a9e57a8u, 0x528224ccu,
    /* aot_shared_cache.6 */
    0x0770d364u, 0x0f6c0a30u, 0x176af50cu, 0x1f67d0a0u, 0x2753a004u, 0x2f499e70u, 0x3745a894u, 0x3f3ecb60u,
};

/* Returns the page offset of the first instruction to change, or 0 if there is none. Changes them only if write is set. */
static inline uint32_t rosetta_timebase_fix(volatile uint32_t *page, uint64_t file_off, uint64_t hz, int write) {
    uint32_t at = 0;
    if (file_off == (ROSETTA_CHECK & ~0x3fffu)) at = ROSETTA_CHECK & 0x3fffu;
    for (uint32_t i = 0; at == 0 && i < sizeof rosetta_scale / sizeof rosetta_scale[0]; i++)
        if (file_off == (rosetta_scale[i] & ~0x3fffu)) at = rosetta_scale[i] & 0x3fffu;
    /* A tick is (3e9 / hz) / 3 ns, and the multiplier must be a whole 16-bit number. */
    if (at == 0 || hz == 24000000u || hz == 0 || hz > 3000000000u || 3000000000u % hz != 0 || 3000000000u / hz > 0xffffu)
        return 0;
    volatile uint32_t *p = page + at / 4;
    if (file_off == (ROSETTA_CHECK & ~0x3fffu)) {
        if (p[0] != 0xd53be008u ||                     /* mrs x8, cntfrq_el0 */
            p[1] != ROSETTA_MOV_W9(24000000u & 0xffffu) || p[2] != ROSETTA_MOVK_W9_HI(24000000u >> 16) ||
            p[3] != 0xeb09011fu)                       /* cmp x8, x9 */
            return 0;
        if (write) {
            p[1] = ROSETTA_MOV_W9(hz & 0xffffu);
            p[2] = ROSETTA_MOVK_W9_HI(hz >> 16);
        }
        return at + 4;
    }
    if (p[-5] != 0xd53be056u ||                        /* mrs x22, cntvct_el0 */
        p[0] != ROSETTA_MOV_X23(125) ||
        p[1] != 0x9b177ed6u ||                         /* mul x22, x22, x23 */
        p[2] != 0xb201f3f7u || p[3] != 0xf2955577u)    /* x23 = 0xaaaaaaaaaaaaaaab, to divide by 3 */
        return 0;
    if (write) p[0] = ROSETTA_MOV_X23(3000000000u / hz);
    return at;
}
#endif
