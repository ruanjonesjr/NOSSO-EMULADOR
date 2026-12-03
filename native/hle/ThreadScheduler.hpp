#pragma once

#include "KernelObject.hpp"
#include "../core/Aarch64Cpu.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace nosso::hle {

enum class GuestThreadState : uint8_t {
    Created,
    Ready,
    Running,
    Waiting,
    Terminated
};

using GuestCpuContext = nosso::CpuContext;

class KernelThread final : public KernelObject {
public:
    KernelThread(uint64_t id, uint64_t processId, int32_t priority, const GuestCpuContext& context) noexcept;

    uint64_t id() const noexcept { return id_; }
    uint64_t processId() const noexcept { return processId_; }
    int32_t priority() const noexcept { return priority_; }
    void setPriority(int32_t priority) noexcept { priority_ = priority; }
    GuestThreadState state() const noexcept { return state_; }
    void setState(GuestThreadState state) noexcept { state_ = state; }
    GuestCpuContext& context() noexcept { return context_; }
    const GuestCpuContext& context() const noexcept { return context_; }

private:
    uint64_t id_{0};
    uint64_t processId_{0};
    int32_t priority_{0};
    GuestThreadState state_{GuestThreadState::Created};
    GuestCpuContext context_{};
};

// Deterministic priority scheduler. Lower numeric priority wins; equal
// priorities are selected round-robin by rotating the ready queue.
class ThreadScheduler final {
public:
    std::shared_ptr<KernelThread> create(int32_t priority, const GuestCpuContext& context, uint64_t processId = 1);
    size_t terminateProcessThreads(uint64_t processId);
    std::shared_ptr<KernelThread> find(uint64_t id) const;
    std::shared_ptr<KernelThread> scheduleNext();
    bool yield(uint64_t id);
    bool setWaiting(uint64_t id);
    bool wake(uint64_t id);
    bool setPriority(uint64_t id, int32_t priority);
    bool terminate(uint64_t id);
    void reset() noexcept;
    size_t threadCount() const noexcept;
    size_t liveThreadCount() const noexcept;

private:
    mutable std::mutex mutex_;
    std::unordered_map<uint64_t, std::shared_ptr<KernelThread>> threads_;
    std::vector<uint64_t> readyQueue_;
    uint64_t nextId_{1};
    uint64_t runningId_{0};
};

} // namespace nosso::hle
