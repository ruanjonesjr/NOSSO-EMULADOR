#pragma once

#include "KernelObject.hpp"

#include <cstdint>
#include <mutex>

namespace nosso::hle {

// Kernel event primitive. Auto-reset events release one waiter in a future
// scheduler implementation; manual-reset events remain signaled until reset.
class KernelEvent final : public KernelObject {
public:
    explicit KernelEvent(bool manualReset = false, bool initiallySignaled = false) noexcept;

    void signal() noexcept;
    void reset() noexcept;
    bool tryWait() noexcept;
    bool isSignaled() const noexcept;

private:
    mutable std::mutex mutex_;
    bool manualReset_{false};
    bool signaled_{false};
};

// Guest mutex primitive. Ownership is represented by the guest thread ID,
// never by a host std::thread ID.
class KernelMutex final : public KernelObject {
public:
    explicit KernelMutex(uint64_t initialOwner = 0) noexcept;

    bool lock(uint64_t guestThreadId) noexcept;
    bool unlock(uint64_t guestThreadId) noexcept;
    uint64_t owner() const noexcept;

private:
    mutable std::mutex mutex_;
    uint64_t owner_{0};
};

} // namespace nosso::hle
