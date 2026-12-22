/* SPDX-License-Identifier: MIT */
/* Rosetta 2's runtime (26B131) requires a 24 MHz counter: it compares CNTFRQ_EL0 with 24000000 and turns ticks
 * into nanoseconds with ticks * 125 / 3. rosetta_timebase_fix() puts another frequency into those two places of a
 * 16 KB code page. The pages are recognized by their offsets and the instructions around each place. */
#ifndef ROSETTA_TIMEBASE_H
#define ROSETTA_TIMEBASE_H
#include <stdint.h>

#define ROSETTA_MOV_W9(imm) (0x52800009u | ((uint32_t)(imm) << 5))
#define ROSETTA_MOVK_W9_HI(imm) (0x72a00009u | ((uint32_t)(imm) << 5))
#define ROSETTA_MOV_X23(imm) (0xd2800017u | ((uint32_t)(imm) << 5))

/* Returns the page offset of the first instruction to change, or 0 if there is none. Changes them only if write is set. */
static inline uint32_t rosetta_timebase_fix(volatile uint32_t *page, uint64_t hz, int write) {
    volatile uint32_t *check = page + 0x1880 / 4; /* file offset 0x5880 */
    volatile uint32_t *scale = page + 0x1364 / 4; /* file offset 0x21364 */
    /* A tick is (3e9 / hz) / 3 ns, and the multiplier must be a whole 16-bit number. */
    if (hz == 24000000u || hz == 0 || hz > 3000000000u || 3000000000u % hz != 0 || 3000000000u / hz > 0xffffu)
        return 0;
    if (check[0] == 0xd53be008u &&                     /* mrs x8, cntfrq_el0 */
        check[1] == ROSETTA_MOV_W9(24000000u & 0xffffu) && check[2] == ROSETTA_MOVK_W9_HI(24000000u >> 16) &&
        check[3] == 0xeb09011fu) {                     /* cmp x8, x9 */
        if (write) {
            check[1] = ROSETTA_MOV_W9(hz & 0xffffu);
            check[2] = ROSETTA_MOVK_W9_HI(hz >> 16);
        }
        return 0x1884;
    }
    if (scale[-5] == 0xd53be056u &&                    /* mrs x22, cntvct_el0 */
        scale[0] == ROSETTA_MOV_X23(125) &&
        scale[1] == 0x9b177ed6u &&                     /* mul x22, x22, x23 */
        scale[2] == 0xb201f3f7u && scale[3] == 0xf2955577u) { /* x23 = 0xaaaaaaaaaaaaaaab, to divide by 3 */
        if (write) scale[0] = ROSETTA_MOV_X23(3000000000u / hz);
        return 0x1364;
    }
    return 0;
}
#endif
