// SPDX-License-Identifier: MIT
/* What apps read to identify the machine, set so that Geekbench Browser keeps its results.
 * Same idea as Project Malum b576465 for the Pi 5, written for the Astra:
 *   - /chosen effective-production-status-ap = 1. The vmapple device tree says 0, a dev-fused prototype, and
 *     Geekbench Browser drops results from those (it answers {"id":0}). Boot-arg malum_devfused=1 keeps 0.
 *   - en0 gets IOPrimaryInterface = true. Apps find the machine's MAC address by matching that property; Geekbench
 *     hashes it into its system_uuid. en0 here is Apple's driver for the BMC's USB network adapter, which says No. */

#include "vma2_kpi.hpp"

using namespace ravyn;

namespace {

OSObject *obj(void *p) { return reinterpret_cast<OSObject *>(p); }

void publish_production_status() {
    int devfused = 0;
    if (kpi_PE_parse_boot_argn("malum_devfused", &devfused, sizeof(devfused)) && devfused == 1) {
        klog("[ALTRA-SYSINFO] malum_devfused=1: effective-production-status-ap left as booted\n");
        return;
    }
    OSObject *chosen =
        reinterpret_cast<OSObject *>(kpi_IORegistryEntry_fromPath("IODeviceTree:/chosen", nullptr, nullptr, nullptr, nullptr));
    const uint32_t production = 1u;
    OSData *value = kpi_OSData_withBytes(&production, sizeof(production));
    const bool ok = chosen && value && kpi_IORegistryEntry_setPropObj(chosen, "effective-production-status-ap", obj(value));
    if (value) kpi_OSObject_release(obj(value));
    if (chosen) kpi_OSObject_release(chosen);
    klog("[ALTRA-SYSINFO] effective-production-status-ap=1: %d\n", ok);
}

/* en0 appears once Apple's USB stack has found the adapter, well after this kext starts. */
void mark_en0_primary(void *) {
    for (int i = 0; i < 600; ++i, kpi_IOSleep(1000u)) {
        OSDictionary *match = kpi_IOService_serviceMatching("IOEthernetInterface", nullptr);
        OSObject *props = kpi_OSDictionary_withCapacity(1u);
        OSObject *name = kpi_OSString_withCString("en0");
        IOService *en0 = nullptr;
        if (match && props && name && kpi_OSDictionary_setObject(props, "BSD Name", name) &&
            kpi_OSDictionary_setObject(obj(match), "IOPropertyMatch", props))
            en0 = kpi_IOService_copyMatchingService(match);
        if (name) kpi_OSObject_release(name);
        if (props) kpi_OSObject_release(props);
        if (match) kpi_OSObject_release(obj(match));
        if (!en0) continue;
        const bool ok = kpi_IORegistryEntry_setPropBool(en0, "IOPrimaryInterface", true);
        kpi_OSObject_release(obj(en0));
        klog("[ALTRA-SYSINFO] en0 IOPrimaryInterface after %d s: %d\n", i, ok);
        return;
    }
    klog("[ALTRA-SYSINFO] no en0 after 600 s\n");
}

} // namespace

void altra_publish_sysinfo() noexcept {
    publish_production_status();
    kpi_IOCreateThread(mark_en0_primary, nullptr);
}
