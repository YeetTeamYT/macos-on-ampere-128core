/* SPDX-License-Identifier: MIT */
/* Host check: known colors survive RGB -> 10-bit YCbCr -> RGB10A2. */
#include <stdio.h>
#include <stdlib.h>
#include "../malum-metal/malum_ycbcr.h"
int main(void) {
    static const float col[][3] = {{0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {.2f, .5f, .8f}};
    static const float k[][2] = {{.299f, .114f}, {.2126f, .0722f}, {.2627f, .0593f}};
    for (int full = 0; full < 2; full++)
        for (int m = 0; m < 3; m++)
            for (unsigned n = 0; n < sizeof col / sizeof *col; n++) {
                const float *p = col[n], kr = k[m][0], kb = k[m][1];
                float l = kr * p[0] + (1 - kr - kb) * p[1] + kb * p[2];
                float u = (p[2] - l) / (2 * (1 - kb)), v = (p[0] - l) / (2 * (1 - kr));
                uint16_t y[4], c[2];
                for (int i = 0; i < 4; i++) y[i] = (uint16_t)((full ? l * 1023 : 64 + l * 876) + .5f) << 6;
                c[0] = (uint16_t)(512 + u * (full ? 1023 : 896) + .5f > 1023 ? 1023 : 512 + u * (full ? 1023 : 896) + .5f) << 6;
                c[1] = (uint16_t)(512 + v * (full ? 1023 : 896) + .5f > 1023 ? 1023 : 512 + v * (full ? 1023 : 896) + .5f) << 6;
                uint32_t o[4];
                malum_ycbcr10_to_rgb10a2(o, 2, 2, (uint8_t *)y, 4, (uint8_t *)c, 4, full, kr, kb);
                for (int i = 0; i < 4; i++)
                    for (int q = 0; q < 3; q++)
                        if (abs((int)(o[i] >> (10 * q) & 1023) - (int)(p[q] * 1023 + .5f)) > 3) {
                            printf("full %d matrix %d color %u channel %d: %u\n", full, m, n, q, o[i] >> (10 * q) & 1023);
                            return 1;
                        }
            }
    puts("ok");
    return 0;
}
