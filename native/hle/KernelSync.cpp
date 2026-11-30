#include "KernelSync.hpp"

namespace nosso::hle {

KernelEvent::KernelEvent(bool manualReset, bool initiallySignaled) noexcept
    : KernelObject(KernelObjectType::Event),
      manualReset_(manualReset),
      signaled_(initiallySignaled) {}

void KernelEvent::signal() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    signaled_ = true;
}

void KernelEvent::reset() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    signaled_ = false;
}

bool KernelEvent::tryWait() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!signaled_) return false;
    if (!manualReset_) signaled_ = false;
    return true;
}

bool KernelEvent::isSignaled() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return signaled_;
}

KernelMutex::KernelMutex(uint64_t initialOwner) noexcept
    : KernelObject(KernelObjectType::Mutex), owner_(initialOwner) {}

bool KernelMutex::lock(uint64_t guestThreadId) noexcept {
    if (guestThreadId == 0) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (owner_ != 0 && owner_ != guestThreadId) return false;
    owner_ = guestThreadId;
    return true;
}

bool KernelMutex::unlock(uint64_t guestThreadId) noexcept {
    if (guestThreadId == 0) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (owner_ != guestThreadId) return false;
    owner_ = 0;
    return true;
}

uint64_t KernelMutex::owner() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return owner_;
}

} // namespace nosso::hle
