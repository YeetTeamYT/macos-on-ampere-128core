// SPDX-License-Identifier: MIT
#pragma once
/* The machine's addresses and the macOS drive's serial, which pack_altra.py copies from machines/NAME.conf into
 * /chosen of the boot device tree as malum-* properties. A driver that misses one does nothing. */

#include "vma2_kpi.hpp"

namespace malum::machine {

/* SecureDT's failure for the last read (step 1 lookup, 2 property; * 1000 + its return), 0 if none */
inline int g_failure;
/* whether a read was served by the IORegistry's copy of /chosen */
inline bool g_registry;

/* Copies a /chosen property into out; returns its size, or 0 if it is missing or bigger than room. */
inline unsigned int property(const char *name, uint8_t *out, unsigned int room) {
    const void *entry = nullptr, *value = nullptr;
    unsigned int size = 0;
    const int found = kpi_SecureDTLookupEntry(nullptr, "/chosen", &entry);
    const int got = found == 0 && entry ? kpi_SecureDTGetProperty(entry, name, &value, &size) : 0;
    g_failure = found != 0 || !entry ? 1000 + found : got != 0 ? 2000 + got : 0;
    malum::OSObject *reg = nullptr;
    if (g_failure) {
        /* IODeviceTreeAlloc makes every DT property an OSData */
        reg = reinterpret_cast<malum::OSObject *>(
            kpi_IORegistryEntry_fromPath("IODeviceTree:/chosen", nullptr, nullptr, nullptr, nullptr));
        const malum::OSObject *data = reg ? kpi_IORegistryEntry_getProperty(reg, name) : nullptr;
        value = data ? kpi_OSData_getBytesNoCopy(data) : nullptr;
        size = data ? kpi_OSData_getLength(data) : 0u;
        g_registry = g_registry || value;
    }
    if (!value || size > room) size = 0;
    for (unsigned int i = 0; i < size; ++i) out[i] = static_cast<const uint8_t *>(value)[i];
    if (reg) kpi_OSObject_release(reg);
    return size;
}

/* a number of 4 or 8 bytes, little-endian */
inline bool number(const char *name, uint64_t *out) {
    uint8_t b[8];
    const unsigned int size = property(name, b, sizeof(b));
    if (size != 4u && size != 8u) return false;
    uint64_t v = 0;
    for (unsigned int i = size; i-- > 0;) v = v << 8 | b[i];
    *out = v;
    return true;
}

/* a string, which must fit with its terminator */
inline bool text(const char *name, char *out, unsigned int room) {
    const unsigned int size = property(name, reinterpret_cast<uint8_t *>(out), room);
    if (size == 0u || out[size - 1u] != '\0') {
        if (room) out[0] = '\0';
        return false;
    }
    return true;
}

} // namespace malum::machine
