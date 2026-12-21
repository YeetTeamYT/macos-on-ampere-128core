// SPDX-License-Identifier: MIT
#pragma once

#include "vma2_kpi.hpp"

namespace altra {

/* OSKext::sKextLock in 26B131, which has no symbol; see nvme_bcm2712.cpp */
inline constexpr uintptr_t kOSKextLockVa = 0xfffffe000ac7cb08ULL;

/* Loading kexts takes OSKext's lock before OSMetaClass's; registering a class does the opposite. Take OSKext's first. */
class KextLock {
public:
    KextLock() noexcept : lock_(*reinterpret_cast<ravyn::IORecursiveLock *const *>(kOSKextLockVa)) {
        kpi_IORecursiveLockLock(lock_);
    }
    ~KextLock() { kpi_IORecursiveLockUnlock(lock_); }
    KextLock(const KextLock &) = delete;
    KextLock &operator=(const KextLock &) = delete;

private:
    ravyn::IORecursiveLock *lock_;
};

} // namespace altra
