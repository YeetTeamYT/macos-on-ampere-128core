// SPDX-License-Identifier: MIT
#pragma once
/* The machine's addresses and the macOS drive's serial, which pack_altra.py copies from machines/NAME.conf into
 * /chosen of the boot device tree as malum-* properties. A driver that misses one does nothing. */

#include "vma2_kpi.hpp"

namespace ravyn::machine {

inline const void *chosen() {
    const void *entry = nullptr;
    return kpi_SecureDTLookupEntry(nullptr, "/chosen", &entry) == 0 ? entry : nullptr;
}

/* a number of 4 or 8 bytes, little-endian */
inline bool number(const char *name, uint64_t *out) {
    const void *entry = chosen(), *value = nullptr;
    unsigned int size = 0;
    if (!entry || kpi_SecureDTGetProperty(entry, name, &value, &size) != 0 || (size != 4u && size != 8u)) return false;
    const auto *b = static_cast<const uint8_t *>(value);
    uint64_t v = 0;
    for (unsigned int i = size; i-- > 0;) v = v << 8 | b[i];
    *out = v;
    return true;
}

/* a string, which must fit with its terminator */
inline bool text(const char *name, char *out, unsigned int room) {
    const void *entry = chosen(), *value = nullptr;
    unsigned int size = 0;
    if (!entry || kpi_SecureDTGetProperty(entry, name, &value, &size) != 0 || size == 0u || size > room) return false;
    const auto *s = static_cast<const char *>(value);
    if (s[size - 1u] != '\0') return false;
    for (unsigned int i = 0; i < size; ++i) out[i] = s[i];
    return true;
}

} // namespace ravyn::machine
