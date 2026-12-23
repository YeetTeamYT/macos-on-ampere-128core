// SPDX-License-Identifier: MIT
#pragma once

#include "vma2_kpi.hpp"

namespace altra {

/* Loading kexts takes OSKext's lock before OSMetaClass's; registering a class does the opposite. Take OSKext's first.
 * Malum's preModLoad/postModLoad (osmetaclass_lock.cpp) now take it too; it is recursive, so this nests. */
class KextLock {
public:
    KextLock() noexcept : lock_(kpi_OSKext_sKextLock) {
        if (lock_) kpi_IORecursiveLockLock(lock_);
    }
    ~KextLock() {
        if (lock_) kpi_IORecursiveLockUnlock(lock_);
    }
    KextLock(const KextLock &) = delete;
    KextLock &operator=(const KextLock &) = delete;

private:
    malum::IORecursiveLock *lock_;
};

} // namespace altra
