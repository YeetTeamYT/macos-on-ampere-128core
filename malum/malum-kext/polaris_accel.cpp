// SPDX-License-Identifier: MIT
#include "polaris_accel.hpp"
#include "kext_lock_altra.hpp"

using namespace ravyn;

namespace pectin::pci::polaris {
namespace {

// GFX8 register offsets (dword index) and packets, from amdgpu's VI headers
// (gfx_8_0_d.h, oss_3_0_d.h, vid.h); pectin-amdgpu's gfx8.cpp uses the same.
constexpr uint32_t kHdpDebug0 = 0xbcc;          // mmHDP_DEBUG0: invalidate the HDP read cache
constexpr uint32_t kHdpFlush = 0x1520;          // mmHDP_MEM_COHERENCY_FLUSH_CNTL
constexpr uint32_t kRb0Rptr = 0x21c0;           // mmCP_RB0_RPTR
constexpr uint32_t kRb0Wptr = 0x3045;           // mmCP_RB0_WPTR
constexpr uint32_t kConfigMemsize = 0x150a;     // mmCONFIG_MEMSIZE: VRAM MiB once posted
constexpr uint32_t kAgpTop = 0x80a, kAgpBot = 0x80b, kAgpBase = 0x80c; // mmMC_VM_AGP_*, as gfx8.cpp has them
constexpr uint32_t kApertureLow = 0x80d, kApertureHigh = 0x80e; // mmMC_VM_SYSTEM_APERTURE_LOW/HIGH_ADDR
constexpr uint64_t kHostOffset = 1ull << 48;    // ALLOC's offsets in the host window start here
constexpr uint32_t kIndirectBuffer = 0x3f, kEventWriteEop = 0x47, kNop = 0x10;
constexpr uint32_t packet3(uint32_t op, uint32_t count) { return 3u << 30 | (count & 0x3fffu) << 16 | op << 8; }
// gfx_v8_0_ring_emit_fence_gfx: flush and invalidate TC L1/L2, then write a
// 32-bit value at end of pipe.
constexpr uint32_t kEopFlush = 1u << 15 | 1u << 16 | 1u << 17 | 0x14u | 5u << 8;

constexpr IOReturn kIOReturnTimeout = static_cast<IOReturn>(0xe00002d6U); // IOReturn.h
constexpr IOReturn kIOReturnNotPrivileged = static_cast<IOReturn>(0xe00002c1U); // IOReturn.h
constexpr unsigned kSvcBytes = 0x400, kClientBytes = 0x200;
constexpr unsigned kClientRoot = 0x1f8; // after the IOUserClient fields

// A VRAM range a client allocated (aperture offsets), kept sorted by offset.
struct Block {
    uint64_t offset, size;
    const void *owner; // the user client
};
constexpr unsigned kMaxBlocks = 1024;

struct Accel {
    CustomMetaClass svc, client;
    uint64_t *svcMethods, *clientMethods;
    void (*clientBaseDtor)(void *);
    IOLock *lock;
    MmioRegion regs, ring, fence, cursor;
    uint64_t vramCpu, vramBytes, regsCpu, fbMc, clientOffset, clientBytes, hostPa, hostBytes;
    uint32_t regsBytes, romBytes, subsystem;
    uint16_t device;
    uint8_t revision;
    IOMemoryDescriptor *rom;
    IOService *service, *nub;
    uint64_t ringOffset, fenceOffset;
    uint32_t vramMiB, ringMask, wptr, seq;
    bool ready;
    uint64_t cursorSum; // of the glyph in VRAM, so a move alone writes no pixels
    uint32_t blockCount;
    Block *blocks; // kMaxBlocks
};
// The kext's RW section is full: state lives on the heap, reached through
// the cloned method tables' unused type slot.
Accel *owner(const void *self) { return reinterpret_cast<Accel *>((*static_cast<const uint64_t *const *>(self))[-1]); }
uint8_t &is_root(void *self) { return static_cast<uint8_t *>(self)[kClientRoot]; }

uint32_t rd(Accel *a, uint32_t reg) { return a->regs.rd32(reg * 4); }
void wr(Accel *a, uint32_t reg, uint32_t v) { a->regs.wr32(reg * 4, v); }
uint32_t fence_value(Accel *a) {
    wr(a, kHdpDebug0, 1);
    (void)rd(a, kHdpDebug0);
    return a->fence.rd32(0);
}

OSObject *no_factory(const OSMetaClass *) { return nullptr; }
void permanent(void *) {}
const OSMetaClass *svc_meta(const void *self) { return owner(self)->svc.as_meta(); }
const OSMetaClass *client_meta(const void *self) { return owner(self)->client.as_meta(); }
void client_dtor_d1(void *self) {
    if (auto *base = owner(self)->clientBaseDtor) base(self);
}
void client_dtor_d0(void *self) {
    client_dtor_d1(self);
    kpi_IOFreeData(self, kClientBytes);
}
// VRAM the VBIOS may keep for itself at the top (ATOM firmware scratch).
constexpr uint64_t kTopReserve = 16u << 20;
// First fit in the client area, or with `high` in the VRAM above the CPU's
// aperture (GPU-only); 64 KiB granules.
IOReturn alloc(Accel *a, const void *client, uint64_t bytes, uint64_t flags, uint64_t *offset) {
    const uint64_t size = (bytes + 0xffff) & ~uint64_t(0xffff);
    const uint64_t vramEnd = uint64_t(a->vramMiB) << 20;
    const bool high = flags & 1, host = flags & 2;
    uint64_t lo = high ? a->vramBytes : a->clientOffset;
    uint64_t hi = high ? (vramEnd > lo + kTopReserve ? vramEnd - kTopReserve : lo) : lo + a->clientBytes;
    if (host) lo = kHostOffset, hi = kHostOffset + a->hostBytes;
    if (!bytes || size > hi - lo || a->blockCount == kMaxBlocks) return kIOReturnNoMemory;
    uint64_t at = lo;
    unsigned i = 0;
    while (i < a->blockCount && a->blocks[i].offset < lo) ++i;
    for (; i < a->blockCount && a->blocks[i].offset < hi && a->blocks[i].offset - at < size; ++i)
        at = a->blocks[i].offset + a->blocks[i].size;
    if (hi - at < size) return kIOReturnNoMemory;
    for (unsigned j = a->blockCount++; j > i; --j) a->blocks[j] = a->blocks[j - 1];
    a->blocks[i] = {at, size, client};
    *offset = at;
    return kIOReturnSuccess;
}
// Frees the client's block at offset, or with all, every block it holds.
void release(Accel *a, const void *client, uint64_t offset, bool all) {
    unsigned kept = 0;
    for (unsigned i = 0; i < a->blockCount; ++i)
        if (a->blocks[i].owner != client || (!all && a->blocks[i].offset != offset)) a->blocks[kept++] = a->blocks[i];
    a->blockCount = kept;
}

IOReturn client_close(void *self) {
    Accel *a = owner(self);
    kpi_IOLockLock(a->lock);
    release(a, self, 0, true);
    kpi_IOLockUnlock(a->lock);
    kpi_IOService_terminate(static_cast<IOService *>(self), 0);
    return kIOReturnSuccess;
}
IOReturn client_memory(void *self, uint32_t type, IOOptionBits *options, IOMemoryDescriptor **memory) {
    Accel *a = owner(self);
    if (!memory || type > 3) return kIOReturnBadArgument;
    if (type == 1 && !is_root(self)) return kIOReturnNotPrivileged;
    if (type == 3) {
        if (!a->hostBytes) return kIOReturnNotReady;
        auto *md = kpi_IOMemoryDescriptor_withPhysicalAddress(a->hostPa, a->hostBytes, kIODirectionInOut);
        if (!md) return kIOReturnNoMemory;
        *memory = md;
        if (options) *options = 0; // the default: write-back, from pmap-io-ranges; the GPU's DMA snoops (boot 23)
        return kIOReturnSuccess;
    }
    if (type == 2) {
        if (!a->rom) return kIOReturnNotReady;
        kpi_OSObject_retain(reinterpret_cast<const OSObject *>(a->rom)); // the caller releases it
        *memory = a->rom;
        return kIOReturnSuccess;
    }
    auto *md = type ? kpi_IOMemoryDescriptor_withPhysicalAddress(a->regsCpu, a->regsBytes, kIODirectionInOut)
                    : kpi_IOMemoryDescriptor_withPhysicalAddress(a->vramCpu, a->vramBytes, kIODirectionInOut);
    if (!md) return kIOReturnNoMemory;
    *memory = md;
    if (options) *options = type ? 0x100u : 0x400u; // kIOMapInhibitCache, kIOMapWriteCombineCache
    return kIOReturnSuccess;
}

bool map(Accel *a, MmioRegion &r, uint64_t &mapped, uint64_t offset, uint32_t bytes) {
    if (offset + bytes > a->vramBytes || (offset & 3)) return false;
    if (r.valid() && mapped == offset) return true;
    if (!r.map(a->vramCpu + offset, bytes)) return false;
    mapped = offset;
    return true;
}

IOReturn handoff(Accel *a, const uint64_t *in) {
    const uint64_t dwords = in[1];
    if (!dwords || dwords > (1u << 16) || (dwords & (dwords - 1)) || in[2] >= dwords) return kIOReturnBadArgument;
    a->ready = false;
    if (!map(a, a->ring, a->ringOffset, in[0], uint32_t(dwords * 4)) || !map(a, a->fence, a->fenceOffset, in[3], 4))
        return kIOReturnBadArgument;
    a->ringMask = uint32_t(dwords - 1);
    a->wptr = uint32_t(in[2]);
    a->seq = uint32_t(in[4]);
    a->fbMc = in[5];
    a->clientOffset = in[6];
    a->clientBytes = in[7];
    a->blockCount = 0; // a new GPU start: earlier allocations are gone
    if (a->hostBytes) {
        // GPU address = host physical address in the window (address - BOT + BASE, 4 MiB units). The system
        // aperture must cover it as well as VRAM, or the writes go nowhere (boot 22).
        wr(a, kAgpBase, uint32_t(a->hostPa >> 22));
        wr(a, kAgpBot, uint32_t(a->hostPa >> 22));
        wr(a, kAgpTop, uint32_t((a->hostPa + a->hostBytes - 1) >> 22));
    }
    // VMID 0 has no page table: an access outside the system aperture goes out as a raw bus address and never
    // completes, hanging the GPU (boots 27-28). Spanning all 40 bits sends every miss of VRAM and the window to
    // pectin's scratch page (MC_VM_SYSTEM_APERTURE_DEFAULT_ADDR) instead (boot 29).
    wr(a, kApertureLow, 0);
    wr(a, kApertureHigh, 0x0fffffffu);
    // The card was posted after publish(): CONFIG_MEMSIZE is valid now.
    const uint32_t mib = rd(a, kConfigMemsize);
    if (mib && mib != 0xffffffffu && mib != a->vramMiB) {
        a->vramMiB = mib;
        kpi_IORegistryEntry_setPropU64(a->nub, "VRAM,totalMB", mib, 32);
        kpi_IORegistryEntry_setPropU64(a->service, "VRAM,totalMB", mib, 32);
    }
    a->ready = true;
    return kIOReturnSuccess;
}

// One INDIRECT_BUFFER and an end-of-pipe fence, padded to 8 dwords as amdgpu does.
IOReturn submit(Accel *a, uint64_t ib, uint64_t dwords, uint64_t *seq) {
    if (!dwords || dwords > 0xfffff || (ib & 3)) return kIOReturnBadArgument;
    const uint32_t used = (a->wptr - rd(a, kRb0Rptr)) & a->ringMask;
    if (a->ringMask - used < 16) return kIOReturnBusy;
    auto emit = [a](uint32_t v) { a->ring.wr32((a->wptr++ & a->ringMask) * 4, v); };
    emit(packet3(kIndirectBuffer, 2));
    emit(uint32_t(ib));
    emit(uint32_t(ib >> 32) & 0xffff);
    emit(uint32_t(dwords)); // VMID 0
    const uint64_t fence = a->fbMc + a->fenceOffset;
    emit(packet3(kEventWriteEop, 4));
    emit(kEopFlush);
    emit(uint32_t(fence));
    emit((uint32_t(fence >> 32) & 0xffff) | 1u << 29); // DATA_SEL 1: 32-bit value
    emit(*seq = ++a->seq);
    emit(0);
    while (a->wptr & 7) emit(packet3(kNop, 0x3fff));
    // The client wrote the IB through the BAR: drain the HDP before the CP reads it.
    wr(a, kHdpFlush, 1);
    (void)rd(a, kHdpFlush);
    wr(a, kRb0Wptr, a->wptr & a->ringMask);
    return kIOReturnSuccess;
}

IOReturn wait(Accel *a, uint32_t seq, uint64_t timeoutUs, uint64_t *last) {
    for (uint64_t waited = 0;; waited += 50) {
        *last = fence_value(a);
        if (int32_t(*last - seq) >= 0) return kIOReturnSuccess;
        if (waited >= timeoutUs) return kIOReturnTimeout;
        if (waited < 2000) kpi_IODelay(50);
        else {
            kpi_IOSleep(1);
            waited += 950;
        }
    }
}

// Writes through the BAR wait in the HDP until this; the display engine reads VRAM behind it.
void flush_hdp(void *ctx) {
    auto *a = static_cast<Accel *>(ctx);
    wr(a, kHdpFlush, 1);
    (void)rd(a, kHdpFlush);
}

// CRTC0's cursor (dce_11_2_d.h, dce_11_2_sh_mask.h, dce_11_2_enum.h: AMD, MIT).
constexpr uint32_t kGrphEnable = 0x1a00, kCurControl = 0x1a66, kCurSurfaceAddress = 0x1a67, kCurSize = 0x1a68,
                   kCurSurfaceAddressHigh = 0x1a69, kCurPosition = 0x1a6a, kCurHotSpot = 0x1a6b, kCurUpdate = 0x1a6e;
constexpr uint32_t kCursorEn = 1u, kCursorPremultiplied = 2u << 8, kCursorUpdateLock = 1u << 16;
// Between pectin-amdgpu's scanout (VRAM +16 MiB, under 38 MiB even at 4096x2304) and the clients (+64 MiB).
constexpr uint64_t kCursorOffset = 60u << 20;
constexpr uint32_t kCursorSide = 128u; // the largest cursor; always the whole square, so its pitch is never in doubt
// CRTC0's surface: the address latches at the next vertical blank (GRPH_FLIP_CONTROL's H_RETRACE_EN is 0).
constexpr uint32_t kGrphPrimarySurfaceAddress = 0x1a04, kGrphPrimarySurfaceAddressHigh = 0x1a07;
// The renderer's three scanout buffers (MALUM_GPU_SCANOUT=16), 8 MiB apart: below the cursor at 60 MiB.
constexpr uint64_t kScanoutOffset = 16u << 20, kScanoutSlotBytes = 8u << 20;


IOReturn client_method(void *self, uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *,
                       OSObject *, void *) {
    Accel *a = owner(self);
    static constexpr uint8_t kIn[] = {0, 2, 2, 8, 1, 1, 0, 4, 0}, kOut[] = {7, 1, 1, 0, 1, 0, 7, 0, 2};
    if (!args || selector > 8 || args->scalarInputCount < kIn[selector] ||
        (kOut[selector] && (!args->scalarOutput || args->scalarOutputCount < kOut[selector])))
        return kIOReturnBadArgument;
    const uint64_t *in = args->scalarInput;
    uint64_t *out = args->scalarOutput;
    if ((selector == 3 || selector == 7) && !is_root(self)) return kIOReturnNotPrivileged;
    if (selector && selector != 3 && selector < 6 && !a->ready) return kIOReturnNotReady;
    args->scalarOutputCount = kOut[selector];
    if (selector == 7) {
        // The display needs no ring: pectin-amdgpu modeset programs it from user space.
        uint64_t offset = in[0];
        const uint64_t width = in[1], height = in[2], pitch = in[3];
        // After GPU direct the CRTC may be on any scanout buffer; mirror() shows the first, so copy there.
        if (offset > kScanoutOffset && offset < kScanoutOffset + 3 * kScanoutSlotBytes &&
            (offset - kScanoutOffset) % kScanoutSlotBytes == 0)
            offset = kScanoutOffset;
        if (width && (offset % 8 || pitch % 8 || width > pitch / 4 || height > 4096 ||
                      offset + pitch * height > a->vramBytes))
            return kIOReturnBadArgument;
        return altra::display::mirror(width ? a->vramCpu + offset : 0, uint32_t(width), uint32_t(height),
                                      uint32_t(pitch), flush_hdp, a)
                   ? kIOReturnSuccess
                   : kIOReturnNoMemory;
    }
    if (selector == 8) {
        out[0] = a->hostPa;
        out[1] = a->hostBytes;
        return kIOReturnSuccess;
    }
    if (selector == 6) {
        const uint64_t ids[7] = {a->device, a->revision, a->subsystem & 0xffffu, a->subsystem >> 16, a->romBytes,
                                 a->regsBytes, a->vramBytes};
        for (unsigned i = 0; i < 7; ++i) out[i] = ids[i];
        return kIOReturnSuccess;
    }
    if (selector == 2) return wait(a, uint32_t(in[0]), in[1], out); // no lock: reads only
    kpi_IOLockLock(a->lock);
    IOReturn r = kIOReturnSuccess;
    if (selector == 0) {
        const uint64_t info[7] = {a->ready, a->vramBytes, a->vramMiB, a->fbMc,
                                  a->clientOffset, a->clientBytes, a->ready ? fence_value(a) : 0};
        for (unsigned i = 0; i < 7; ++i) out[i] = info[i];
    } else if (selector == 1) {
        r = submit(a, in[0], in[1], out);
    } else if (selector == 4) {
        r = alloc(a, self, in[0], args->scalarInputCount > 1 ? in[1] : 0, out);
    } else if (selector == 5) {
        release(a, self, in[0], false);
    } else {
        r = handoff(a, in);
    }
    kpi_IOLockUnlock(a->lock);
    return r;
}

IOReturn new_client5(void *self, task_t task, void *security, uint32_t type, OSDictionary *props,
                     IOUserClient **handler) {
    Accel *a = owner(self);
    if (!handler) return kIOReturnBadArgument;
    auto *client = static_cast<IOService *>(kpi_IOMallocData(kClientBytes));
    if (!client) return kIOReturnNoMemory;
    mem_zero(client, kClientBytes);
    kpi_IOUserClient_ctor(client, a->client.as_meta());
    install_vptr(client, a->clientMethods);
    kpi_OSMetaClass_instanceConstructed(a->client.as_meta());
    is_root(client) = kpi_IOUserClient_clientHasPrivilege(security, "root") == kIOReturnSuccess;
    if (kpi_IOUserClient_initWithTask4(client, task, security, type, props) &&
        kpi_IOService_attach(client, static_cast<IOService *>(self)) &&
        kpi_IOService_start(client, static_cast<IOService *>(self))) {
        *handler = reinterpret_cast<IOUserClient *>(client);
        return kIOReturnSuccess;
    }
    kpi_OSObject_release(reinterpret_cast<const OSObject *>(client));
    return kIOReturnError;
}
IOReturn new_client4(void *self, task_t task, void *security, uint32_t type, IOUserClient **handler) {
    return new_client5(self, task, security, type, nullptr, handler);
}

// Marketing name by PCI device and revision, from libdrm's amdgpu.ids (MIT),
// for Polaris 11 (0x67ef, 0x67ff) and Polaris 10/20/30 (0x67df, 0x6fdf):
// the parts this driver brings up. Others get amdgpu's default name.
constexpr const char *kSuffix[] = {"RX Graphics",    "RX 460 Graphics", "Pro Series",     "RX Series",      "RX 560 Series",
                                   "RX 560X",        "550 Series",      "Pro 465",        "RX 550 Series",  "Graphics",
                                   "Pro 580X",       "RX 580 Series",   "RX 570 Series",  "RX 480 Graphics", "RX 470 Graphics",
                                   "RX 470 Series",  "RX 590 Series",   "RX P30PH",       "RX 590 GME",     "RX 580 2048SP"};
constexpr uint16_t kDevice[] = {0x67ef, 0x67ff, 0x67df, 0x6fdf};
constexpr uint8_t kName[][2] = { // revision, device index << 5 | suffix index
    {0xc0, 0},  {0xc1, 1},  {0xc2, 2},  {0xc3, 3},  {0xc5, 1},  {0xc7, 0},  {0xcf, 1},  {0xe0, 4},  {0xe1, 3},
    {0xe2, 5},  {0xe3, 3},  {0xe5, 4},  {0xe7, 4},  {0xef, 6},  {0xff, 1},  {0xc0, 39}, {0xc1, 36}, {0xcf, 36},
    {0xef, 36}, {0xff, 40}, {0xc0, 74}, {0xc1, 75}, {0xc2, 76}, {0xc3, 75}, {0xc4, 77}, {0xc5, 78}, {0xc6, 76},
    {0xc7, 77}, {0xcf, 78}, {0xd7, 78}, {0xe0, 79}, {0xe1, 80}, {0xe3, 67}, {0xe7, 75}, {0xeb, 74}, {0xef, 76},
    {0xf7, 81}, {0xff, 79}, {0xe7, 114}, {0xef, 115}};
void model_name(char *out, uint16_t device, uint8_t revision) {
    const char *suffix = kSuffix[9];
    for (const auto &n : kName)
        if (n[0] == revision && device == kDevice[n[1] >> 5]) suffix = kSuffix[n[1] & 0x1f];
    const char *prefix = "AMD Radeon ";
    while (*prefix) *out++ = *prefix++;
    while ((*out++ = *suffix++)) {}
}

bool prepare(Accel *a, bool gpu) {
    // IOAccelerator's metaclass is built when IOGraphicsFamily loads; registering before that panicked in addInstance.
    if (kpi_OSKextLoadKextWithIdentifier("com.apple.iokit.IOGraphicsFamily") != 0) return false;
    altra::KextLock lock;
    auto *mod = kpi_OSMetaClass_preModLoad("com.apple.driver.FairPlayIOKit");
    if (!mod) return false;
    const bool ok = a->svc.init("PectinPolarisAccelerator", gpu ? &kpi_gMetaClass_IOGPU : &kpi_gMetaClass_IOAccelerator,
                                kSvcBytes, no_factory) &&
                    a->client.init("PectinPolarisUserClient", &kpi_gMetaClass_IOUserClient, kClientBytes, no_factory);
    if (kpi_OSMetaClass_postModLoad(mod) || !ok) return false;
    auto *uc = clone_vtable(kpi_vtable_IOUserClient, kpi::kVtableSlotsIOUserClient);
    auto *sm = gpu ? clone_vtable(kpi_vtable_IOGPU, kpi::kVtableSlotsIOGPU)
                   : clone_vtable(kpi_vtable_IOAccelerator, kpi::kVtableSlotsIOAccelerator);
    if (!uc || !sm) return false;
    a->clientBaseDtor = reinterpret_cast<void (*)(void *)>(uc[kpi::kSlotDtorD1]);
    set_vslot(uc, kpi::kSlotDtorD1, client_dtor_d1);
    set_vslot(uc, kpi::kSlotDtorD0, client_dtor_d0);
    set_vslot(uc, kpi::kSlotGetMetaClass, client_meta);
    set_vslot(uc, kpi::kSlotUCClientClose, client_close);
    set_vslot(uc, kpi::kSlotUCClientMemoryForType, client_memory);
    set_vslot(uc, kpi::kSlotUCExternalMethod, client_method);
    set_vslot(sm, kpi::kSlotDtorD1, permanent);
    set_vslot(sm, kpi::kSlotDtorD0, permanent);
    set_vslot(sm, kpi::kSlotGetMetaClass, svc_meta);
    set_vslot(sm, kpi::kSlotNewUserClient4, new_client4);
    set_vslot(sm, kpi::kSlotNewUserClient5, new_client5);
    uc[-1] = sm[-1] = reinterpret_cast<uintptr_t>(a);
    a->clientMethods = uc;
    a->svcMethods = sm;
    return true;
}

} // namespace

void flip(void *ctx, uint32_t slot) noexcept {
    auto *a = static_cast<Accel *>(ctx);
    if (!a || !a->ready || slot > 2u || !(rd(a, kGrphEnable) & 1u)) return;
    const uint64_t mc = a->fbMc + kScanoutOffset + slot * kScanoutSlotBytes;
    if (rd(a, kGrphPrimarySurfaceAddress) == uint32_t(mc)) return;
    wr(a, kGrphPrimarySurfaceAddressHigh, uint32_t(mc >> 32));
    wr(a, kGrphPrimarySurfaceAddress, uint32_t(mc));
}

void hw_cursor(void *ctx, const uint8_t *px, uint32_t stride, uint32_t w, uint32_t h, int32_t x, int32_t y) noexcept {
    auto *a = static_cast<Accel *>(ctx);
    if (!a || !a->ready || !(rd(a, kGrphEnable) & 1u)) return; // nothing scanned out on CRTC0
    wr(a, kCurUpdate, kCursorUpdateLock);                    // all of it takes effect at once
    if (!px || !w || !h) {
        wr(a, kCurControl, 0);
    } else {
        uint64_t mapped = ~0ull;
        if (!a->cursor.valid() && !map(a, a->cursor, mapped, kCursorOffset, kCursorSide * kCursorSide * 4u)) {
            wr(a, kCurUpdate, 0);
            return;
        }
        uint64_t sum = 0xcbf29ce484222325ull ^ (uint64_t(w) << 32 | h); // FNV-1a over the glyph
        for (uint32_t r = 0; r < h; ++r)
            for (uint32_t c = 0; c < w; ++c)
                sum = (sum ^ reinterpret_cast<const uint32_t *>(px + size_t(r) * stride)[c]) * 0x100000001b3ull;
        if (sum != a->cursorSum) {
            for (uint32_t r = 0; r < kCursorSide; ++r)
                for (uint32_t c = 0; c < kCursorSide; ++c)
                    a->cursor.wr32((r * kCursorSide + c) * 4u,
                                   r < h && c < w ? reinterpret_cast<const uint32_t *>(px + size_t(r) * stride)[c] : 0u);
            flush_hdp(a);
            a->cursorSum = sum;
        }
        const uint64_t mc = a->fbMc + kCursorOffset;
        // The position is unsigned: a cursor past the left or top edge moves its hot spot instead.
        const uint32_t hx = x < 0 ? uint32_t(x < -127 ? 127 : -x) : 0u, hy = y < 0 ? uint32_t(y < -127 ? 127 : -y) : 0u;
        wr(a, kCurSurfaceAddressHigh, uint32_t(mc >> 32));
        wr(a, kCurSurfaceAddress, uint32_t(mc));
        wr(a, kCurSize, (kCursorSide - 1u) << 16 | (kCursorSide - 1u));
        wr(a, kCurPosition, uint32_t(x < 0 ? 0 : x) << 16 | uint32_t(y < 0 ? 0 : y));
        wr(a, kCurHotSpot, hx << 16 | hy);
        wr(a, kCurControl, kCursorEn | kCursorPremultiplied);
    }
    wr(a, kCurUpdate, 0);
}

void publish(IOService *nub, uint64_t vramCpu, uint64_t vramBytes, uint64_t regsCpu, uint32_t regsBytes,
             uint32_t vramMiB, uint16_t device, uint8_t revision, uint32_t subsystem, IOMemoryDescriptor *rom,
             uint32_t romBytes, uint64_t hostPa, uint64_t hostBytes) noexcept {
    auto *a = static_cast<Accel *>(kpi_IOMallocData(sizeof(Accel)));
    if (!a) return;
    mem_zero(a, sizeof(Accel));
    // An IOAccelerator, never an IOGPU: on the Astra Malum's IOGPU drives WindowServer and the VGA output.
    const bool gpu = false;
    a->regsCpu = regsCpu;
    a->regsBytes = regsBytes;
    a->device = device;
    a->revision = revision;
    a->subsystem = subsystem;
    a->rom = rom;
    a->romBytes = romBytes;
    a->nub = nub;
    a->lock = kpi_IOLockAlloc();
    a->blocks = static_cast<Block *>(kpi_IOMallocData(kMaxBlocks * sizeof(Block)));
    a->vramCpu = vramCpu;
    a->vramBytes = vramBytes;
    a->vramMiB = vramMiB;
    a->hostPa = hostPa;
    a->hostBytes = hostBytes;
    if (!a->lock || !a->blocks || !a->regs.map(regsCpu, regsBytes) || !prepare(a, gpu)) {
        klog("[ALTRA-GPU] PectinPolarisAccelerator not published\n");
        return;
    }
    auto *svc = static_cast<IOService *>(kpi_IOMallocData(kSvcBytes));
    if (!svc) return;
    mem_zero(svc, kSvcBytes);
    (gpu ? kpi_IOGPU_ctor : kpi_IOAccelerator_ctor)(svc, a->svc.as_meta());
    install_vptr(svc, a->svcMethods);
    kpi_OSMetaClass_instanceConstructed(a->svc.as_meta());
    if (!kpi_IOService_init(svc, nullptr)) return;
    kpi_IORegistryEntry_setName(svc, "PectinPolarisAccelerator", nullptr);
    kpi_IORegistryEntry_setPropStr(svc, "IOClass", "PectinPolarisAccelerator");
    kpi_IORegistryEntry_setPropStr(svc, "IOUserClientClass", "PectinPolarisUserClient");
    kpi_IORegistryEntry_setPropStr(svc, "IOMatchCategory", "IOAccelerator");
    // Metal loads /Library/GPUBundles/PectinPolaris.bundle for it. The device is
    // headless and removable, so never the default, and WindowServer gets none.
    kpi_IORegistryEntry_setPropStr(svc, "MetalPluginName", "PectinPolaris");
    kpi_IORegistryEntry_setPropStr(svc, "MetalPluginClassName", "PectinPolarisDevice");
    a->service = svc;
    // System Information: the PCI list shows the nub's model; VRAM,totalMB is
    // what it reads for a discrete GPU's memory.
    char model[40];
    model_name(model, device, revision);
    kpi_IORegistryEntry_setPropStr(svc, "model", model);
    unsigned length = 0;
    while (model[length++]) {}
    auto *value = reinterpret_cast<OSObject *>(kpi_OSData_withBytes(model, length));
    if (value) {
        kpi_IORegistryEntry_setPropObj(nub, "model", value);
        kpi_OSObject_release(value);
    }
    if (vramMiB) {
        kpi_IORegistryEntry_setPropU64(nub, "VRAM,totalMB", vramMiB, 32);
        kpi_IORegistryEntry_setPropU64(svc, "VRAM,totalMB", vramMiB, 32);
    }
    if (!kpi_IOService_attach(svc, nub)) return;
    (void)kpi_IOService_start(svc, nub);
    kpi_IOService_registerService(svc, 0);
    klog("[ALTRA-GPU] PectinPolarisAccelerator published (%s)\n", gpu ? "IOGPU" : "IOAccelerator");
}

} // namespace pectin::pci::polaris
