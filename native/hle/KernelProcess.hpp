#pragma once

#include "../core/GuestMemory.hpp"
#include "HandleTable.hpp"
#include "KernelObject.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace nosso::hle {

enum class ProcessState : uint8_t { Created, Running, Terminated };

// Owns one guest address space and one handle namespace. Access to its memory
// is serialized against mapping changes and process termination.
class KernelProcess final : public KernelObject {
public:
    explicit KernelProcess(uint64_t processId) noexcept;

    uint64_t id() const noexcept { return processId_; }
    ProcessState state() const noexcept;

    bool start() noexcept;
    bool terminate() noexcept;

    bool mapMemory(uint64_t address, uint64_t size, nosso::MemoryPermission permission);
    bool unmapMemory(uint64_t address, uint64_t size);
    bool protectMemory(uint64_t address, uint64_t size, nosso::MemoryPermission permission);
    bool readMemory(uint64_t address, void* destination, size_t size) const;
    bool writeMemory(uint64_t address, const void* source, size_t size);
    bool fetchInstruction(uint64_t address, uint32_t& instruction) const;
    bool validateThreadContext(uint64_t entryPoint, uint64_t stackPointer) const;
    // The callback runs while the process memory lock is held. It must use the
    // supplied GuestMemory directly and must not call back into this process.
    template <typename Operation>
    bool accessMemory(Operation&& operation) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != ProcessState::Running) return false;
        std::forward<Operation>(operation)(memory_);
        return true;
    }
    uint64_t mappedBytes() const noexcept;
    uint64_t memoryLimit() const noexcept;
    uint64_t availableMemoryBytes() const noexcept;
    bool setMemoryLimit(uint64_t bytes) noexcept;

    HandleTable::Handle insertHandle(std::shared_ptr<KernelObject> object);
    std::shared_ptr<KernelObject> getHandle(HandleTable::Handle handle) const;
    bool closeHandle(HandleTable::Handle handle);
    size_t handleCount() const noexcept;

private:
    const uint64_t processId_;
    mutable std::mutex mutex_;
    ProcessState state_{ProcessState::Created};
    nosso::GuestMemory memory_;
    HandleTable handles_;
};

} // namespace nosso::hle
