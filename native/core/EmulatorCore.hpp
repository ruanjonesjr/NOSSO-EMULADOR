#pragma once

#include "Aarch64Cpu.hpp"
#include "../hle/SvcDispatcher.hpp"
#include "../hle/ThreadScheduler.hpp"

#include <cstdint>

namespace nosso {

enum class CoreState : uint8_t { Stopped, Ready, Running, Faulted };

class EmulatorCore final {
public:
    bool initialize();
    void shutdown() noexcept;
    bool mapGuestMemory(uint64_t address, uint64_t size, MemoryPermission permission);
    bool loadCode(uint64_t address, const void* bytes, size_t size);
    bool start(uint64_t entryPoint, uint64_t stackPointer = 0) noexcept;
    CpuRunResult runSlice(uint64_t instructionBudget);
    bool registerSvc(uint32_t svcId, hle::SvcDispatcher::Handler handler);
    uint64_t createGuestThread(uint64_t entryPoint, uint64_t stackPointer, int32_t priority);
    bool yieldGuestThread();
    bool waitGuestThread(uint64_t threadId);
    bool wakeGuestThread(uint64_t threadId);
    bool terminateGuestThread(uint64_t threadId);
    CoreState state() const noexcept { return state_; }
    GuestMemory& memory() noexcept { return memory_; }
    hle::ThreadScheduler& scheduler() noexcept { return scheduler_; }
    uint64_t activeThreadId() const noexcept { return activeThreadId_; }

private:
    GuestMemory memory_;
    Aarch64Cpu cpu_;
    hle::SvcDispatcher svcDispatcher_;
    hle::ThreadScheduler scheduler_;
    uint64_t activeThreadId_{0};

    bool switchToNextThread() noexcept;
    CoreState state_{CoreState::Stopped};
};

} // namespace nosso
