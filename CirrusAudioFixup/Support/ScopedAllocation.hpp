// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Owner for objects that are too large for the kernel stack.

#include <IOKit/IOLib.h>

namespace cirrus::support {

    /* Allocates one object and frees it when the owner leaves scope
     *
     * The memory is not initialised and no constructor or destructor runs, so *T* must be a
     * plain structure that its first user fills or clears. Test the owner before using it,
     * because the allocation may fail. Do not use it in interrupt context.
     */
    template <typename T> class ScopedAllocation {
        static_assert(__is_trivially_copyable(T), "ScopedAllocation runs no constructors or destructors");
        T* mObject{static_cast<T*>(IOMalloc(sizeof(T)))};

      public:
        ScopedAllocation() = default;
        ScopedAllocation(const ScopedAllocation&) = delete;
        ScopedAllocation& operator=(const ScopedAllocation&) = delete;
        ~ScopedAllocation() {
            if (mObject) {
                IOFree(mObject, sizeof(T));
            }
        }

        explicit operator bool() const { return mObject != nullptr; }
        T& operator*() const { return *mObject; }
        T* operator->() const { return mObject; }
        T* get() const { return mObject; }
    };

}
