// SPDX-License-Identifier: MIT
/* The Astra's desktop without a GPU: a display for WindowServer on the UEFI screen (the BMC's VGA), and an accelerator
 * service that makes Metal load Malum's plug-in, which then draws on the CPU.
 *
 * Both follow Malum's display_bcm2712.cpp and malum_v3d_service.cpp. iomfb_pi5.cpp does the display's protocol. */

#include "iomfb_pi5.hpp"
#include "vma2_kpi.hpp"

using namespace ravyn;

namespace {

constexpr uint32_t kObjectSize = 0x400u; /* larger than IOGPU (0x338), IOUserClient and IOService */
constexpr uint32_t kCommandLineOffset = 0x6Cu; /* in boot_args, as in pack_altra.py */
constexpr uint32_t kVideoOffset = 40u;
constexpr uintptr_t kOSKextLockVa = 0xfffffe000ac7cb08ULL; /* see nvme_bcm2712.cpp */

struct Video { /* boot_args.Video, filled in by our loader */
    uint64_t base, display, row_bytes, width, height, depth;
};

Video g_video;
uint8_t *g_shadow;         /* what iomfb_pi5 draws */
uint64_t *g_shown;         /* what the screen shows */
volatile uint64_t *g_vram; /* device memory: only aligned stores, and reads are slow */

OSObject *no_alloc(const OSMetaClass *) noexcept {
    return nullptr;
}
void keep(void *) noexcept {}

/* Loading kexts takes OSKext's lock before OSMetaClass's; registering a class does the opposite. Take OSKext's first. */
class KextLock {
public:
    KextLock() noexcept : lock_(*reinterpret_cast<IORecursiveLock *const *>(kOSKextLockVa)) {
        kpi_IORecursiveLockLock(lock_);
    }
    ~KextLock() { kpi_IORecursiveLockUnlock(lock_); }

private:
    IORecursiveLock *lock_;
};

bool add_class(CustomMetaClass &meta, const char *name, const OSMetaClass *super) noexcept {
    KextLock lock;
    void *mod = kpi_OSMetaClass_preModLoad("com.apple.driver.FairPlayIOKit");
    const bool ok = meta.init(name, super, kObjectSize, no_alloc);
    if (mod) kpi_OSMetaClass_postModLoad(mod);
    return ok;
}

/* ---------------------------------------------------------------- display */

/* Writing to the VGA over PCIe is slow, so write only the pixels that changed. */
void copy_to_screen(void *) noexcept {
    const size_t words = g_video.row_bytes * g_video.height / 8u;
    const auto *src = reinterpret_cast<const volatile uint64_t *>(g_shadow);
    for (;;) {
        for (size_t i = 0; i < words; ++i) {
            const uint64_t v = src[i];
            if (v == g_shown[i]) continue;
            g_shown[i] = v;
            g_vram[i] = v;
        }
        kpi_IOSleep(16u);
    }
}

CustomMetaClass g_display_meta;

const OSMetaClass *display_getMetaClass(const void *) noexcept {
    return g_display_meta.as_meta();
}

IOService *make_display_parent() noexcept {
    if (!add_class(g_display_meta, "AltraDisplay", &kpi_gMetaClass_IOService)) return nullptr;
    uint64_t *vptr = clone_vtable(kpi_vtable_IOService, kpi::kVtableSlotsIOService);
    void *mem = kpi_IOMallocData(kObjectSize);
    IOService *resources = kpi_IOService_getResourceService();
    if (!vptr || !mem || !resources) return nullptr;
    set_vslot(vptr, kpi::kSlotDtorD1, keep);
    set_vslot(vptr, kpi::kSlotDtorD0, keep);
    set_vslot(vptr, kpi::kSlotGetMetaClass, display_getMetaClass);
    mem_zero(mem, kObjectSize);
    auto *svc = static_cast<IOService *>(mem);
    kpi_IOService_ctor(svc, g_display_meta.as_meta());
    install_vptr(svc, vptr);
    kpi_OSMetaClass_instanceConstructed(g_display_meta.as_meta());
    if (!kpi_IOService_init(svc, nullptr)) return nullptr;
    kpi_IORegistryEntry_setName(svc, "AltraDisplay", nullptr);
    kpi_IORegistryEntry_setPropStr(svc, "device_type", "display");
    kpi_IORegistryEntry_setPropU64(svc, "AAPL,boot-display", 1u, 32u);
    if (!kpi_IOService_attach(svc, resources)) return nullptr;
    kpi_IOService_start(svc, resources);
    kpi_IOService_registerService(svc, 0u);
    return svc;
}

bool start_display() noexcept {
    g_video = *reinterpret_cast<const Video *>(kpi_PE_boot_args() - kCommandLineOffset + kVideoOffset);
    klog("[ALTRA-GFX] screen %llux%llu, %llu bytes per row, at %#llx\n", g_video.width, g_video.height, g_video.row_bytes,
         g_video.base);
    const size_t size = g_video.row_bytes * g_video.height;
    if (g_video.depth != 32u || g_video.width < 1024u || g_video.width > 4096u || g_video.height < 768u ||
        g_video.height > 2304u || g_video.row_bytes < g_video.width * 4u || g_video.row_bytes % 8u != 0u)
        return false;
    if (kpi_OSKextLoadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily") != 0) return false;
    g_vram = reinterpret_cast<volatile uint64_t *>(kpi_ml_io_map(g_video.base, size));
    g_shadow = static_cast<uint8_t *>(kpi_IOMallocData(size));
    g_shown = static_cast<uint64_t *>(kpi_IOMallocData(size));
    IOService *parent = make_display_parent();
    if (!g_vram || !g_shadow || !g_shown || !parent) return false;
    mem_zero(g_shadow, size);
    for (size_t i = 0; i < size / 8u; ++i)
        g_shown[i] = ~0ULL; /* unlike any frame, so the first copy writes everything */

    display::iomfb::Scanout out{};
    out.pixels = g_shadow;
    out.width = static_cast<uint32_t>(g_video.width);
    out.height = static_cast<uint32_t>(g_video.height);
    out.stride = static_cast<uint32_t>(g_video.row_bytes);
    out.frame_bytes = static_cast<uint32_t>(size);
    out.lock = kpi_IOLockAlloc();
    out.refresh_mhz = 60000u;
    out.manufacturer = "";
    out.product_name = "Astra VGA";
    {
        KextLock lock;
        if (!display::iomfb::start(parent, out)) return false;
    }
    kpi_IOCreateThread(copy_to_screen, nullptr);
    return true;
}

/* ------------------------------------------------------------ accelerator */

CustomMetaClass g_client_meta, g_accel_meta;
uint64_t *g_client_vptr;

const OSMetaClass *client_getMetaClass(const void *) noexcept {
    return g_client_meta.as_meta();
}
const OSMetaClass *accel_getMetaClass(const void *) noexcept {
    return g_accel_meta.as_meta();
}

IOReturn client_close(void *self) noexcept {
    kpi_IOService_terminate(static_cast<IOService *>(self), 0u);
    return kIOReturnSuccess;
}

/* The plug-in asks for GPU memory and jobs here, and draws on the CPU when that fails. */
IOReturn client_method(void *, uint32_t, IOExternalMethodArguments *, IOExternalMethodDispatch *, OSObject *,
                       void *) noexcept {
    return kIOReturnUnsupported;
}

IOReturn accel_newUserClient5(void *self, task_t task, void *security, uint32_t type, OSDictionary *props,
                              IOUserClient **handler) noexcept {
    if (!handler) return kIOReturnBadArgument;
    void *mem = kpi_IOMallocData(kObjectSize);
    if (!mem) return kIOReturnNoMemory;
    mem_zero(mem, kObjectSize);
    kpi_IOUserClient_ctor(mem, g_client_meta.as_meta());
    install_vptr(mem, g_client_vptr);
    kpi_OSMetaClass_instanceConstructed(g_client_meta.as_meta());
    auto *svc = static_cast<IOService *>(mem);
    if (!kpi_IOUserClient_initWithTask4(mem, task, security, type, props) ||
        !kpi_IOService_attach(svc, static_cast<IOService *>(self)) ||
        !kpi_IOService_start(svc, static_cast<IOService *>(self))) {
        kpi_OSObject_release(reinterpret_cast<const OSObject *>(mem));
        return kIOReturnError;
    }
    *handler = static_cast<IOUserClient *>(mem);
    return kIOReturnSuccess;
}

IOReturn accel_newUserClient4(void *self, task_t task, void *security, uint32_t type, IOUserClient **handler) noexcept {
    return accel_newUserClient5(self, task, security, type, nullptr, handler);
}

using Destructor = void (*)(void *);
Destructor g_client_destroy;

void client_delete(void *self) noexcept {
    g_client_destroy(self);
    kpi_IOFreeData(self, kObjectSize);
}

bool start_accelerator() noexcept {
    if (kpi_OSKextLoadKextWithIdentifier("com.apple.iokit.IOGPUFamily") != 0) return false;
    if (!add_class(g_client_meta, "AltraAcceleratorUserClient", &kpi_gMetaClass_IOUserClient) ||
        !add_class(g_accel_meta, "AltraAccelerator", &kpi_gMetaClass_IOGPU))
        return false;
    g_client_vptr = clone_vtable(kpi_vtable_IOUserClient, kpi::kVtableSlotsIOUserClient);
    uint64_t *vptr = clone_vtable(kpi_vtable_IOGPU, kpi::kVtableSlotsIOGPU);
    void *mem = kpi_IOMallocData(kObjectSize);
    IOService *resources = kpi_IOService_getResourceService();
    if (!g_client_vptr || !vptr || !mem || !resources) return false;
    g_client_destroy = reinterpret_cast<Destructor>(g_client_vptr[kpi::kSlotDtorD1]);
    set_vslot(g_client_vptr, kpi::kSlotDtorD0, client_delete);
    set_vslot(g_client_vptr, kpi::kSlotGetMetaClass, client_getMetaClass);
    set_vslot(g_client_vptr, kpi::kSlotUCClientClose, client_close);
    set_vslot(g_client_vptr, kpi::kSlotUCExternalMethod, client_method);
    set_vslot(vptr, kpi::kSlotDtorD1, keep);
    set_vslot(vptr, kpi::kSlotDtorD0, keep);
    set_vslot(vptr, kpi::kSlotGetMetaClass, accel_getMetaClass);
    set_vslot(vptr, kpi::kSlotNewUserClient5, accel_newUserClient5);
    set_vslot(vptr, kpi::kSlotNewUserClient4, accel_newUserClient4);

    mem_zero(mem, kObjectSize);
    auto *svc = static_cast<IOService *>(mem);
    kpi_IOGPU_ctor(svc, g_accel_meta.as_meta());
    install_vptr(svc, vptr);
    kpi_OSMetaClass_instanceConstructed(g_accel_meta.as_meta());
    if (!kpi_IOService_init(svc, nullptr)) return false;
    kpi_IORegistryEntry_setName(svc, "AltraAccelerator", nullptr);
    kpi_IORegistryEntry_setPropStr(svc, "IOClass", "AltraAccelerator");
    kpi_IORegistryEntry_setPropStr(svc, "IOMatchCategory", "IOAccelerator");
    kpi_IORegistryEntry_setPropStr(svc, "IOUserClientClass", "AltraAcceleratorUserClient");
    kpi_IORegistryEntry_setPropStr(svc, "MetalPluginName", "RavynV3DMetal");
    kpi_IORegistryEntry_setPropStr(svc, "MetalPluginClassName", "RavynV3DMTLDevice");
    // No IOGLBundleName: AppleMetalOpenGLRenderer aborts ("Unknown GPU!!") on our device, so OpenGL uses GLRendererFloat.
    kpi_IORegistryEntry_setPropStr(svc, "IOGLESBundleName", "AppleMetalGLRenderer");
    kpi_IORegistryEntry_setPropStr(svc, "model", "Software rendering on Ampere Altra");
    kpi_IORegistryEntry_setPropU64(svc, "IOAccelRevision", 2u, 32u);
    kpi_IORegistryEntry_setPropU64(svc, "IOAcceleratorTypes", 1u, 32u);
    kpi_IORegistryEntry_setPropU64(svc, "GPUCoreCount", 1u, 32u);
    if (!kpi_IOService_attach(svc, resources)) return false;
    kpi_IOService_start(svc, resources);
    kpi_IOService_registerService(svc, 0u);
    return true;
}

} // namespace

void altra_start_graphics() noexcept {
    const bool display = start_display();
    const bool accelerator = display && start_accelerator();
    klog("[ALTRA-GFX] display %s, accelerator %s\n", display ? "ok" : "not started", accelerator ? "ok" : "not started");
}
