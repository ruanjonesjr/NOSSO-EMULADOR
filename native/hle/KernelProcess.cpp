#include "KernelProcess.hpp"

#include <utility>

namespace nosso::hle {

KernelProcess::KernelProcess(uint64_t processId) noexcept
    : KernelObject(KernelObjectType::Process), processId_(processId) {}

ProcessState KernelProcess::state() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

bool KernelProcess::start() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (processId_ == 0 || state_ != ProcessState::Created) return false;
    state_ = ProcessState::Running;
    return true;
}

bool KernelProcess::terminate() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == ProcessState::Terminated) return false;
    state_ = ProcessState::Terminated;
    memory_.clear();
    handles_.clear();
    return true;
}

bool KernelProcess::mapMemory(uint64_t address, uint64_t size, nosso::MemoryPermission permission) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.map(address, size, permission);
}

bool KernelProcess::unmapMemory(uint64_t address, uint64_t size) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.unmap(address, size);
}

bool KernelProcess::protectMemory(uint64_t address, uint64_t size, nosso::MemoryPermission permission) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.protect(address, size, permission);
}

bool KernelProcess::readMemory(uint64_t address, void* destination, size_t size) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.read(address, destination, size);
}

bool KernelProcess::writeMemory(uint64_t address, const void* source, size_t size) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.write(address, source, size);
}

bool KernelProcess::fetchInstruction(uint64_t address, uint32_t& instruction) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.fetch32(address, instruction);
}

bool KernelProcess::validateThreadContext(uint64_t entryPoint, uint64_t stackPointer) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != ProcessState::Running || stackPointer == 0) return false;
    uint32_t instruction = 0;
    return memory_.fetch32(entryPoint, instruction) &&
           memory_.isMapped(stackPointer - 1U, 1U, nosso::MemoryPermission::Write);
}

uint64_t KernelProcess::memoryLimit() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return memory_.memoryLimit();
}

uint64_t KernelProcess::availableMemoryBytes() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return memory_.availableBytes();
}

bool KernelProcess::setMemoryLimit(uint64_t bytes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && memory_.setMemoryLimit(bytes);
}

uint64_t KernelProcess::mappedBytes() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return memory_.mappedBytes();
}

HandleTable::Handle KernelProcess::insertHandle(std::shared_ptr<KernelObject> object) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ != ProcessState::Running ? 0 : handles_.insert(std::move(object));
}

std::shared_ptr<KernelObject> KernelProcess::getHandle(HandleTable::Handle handle) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ != ProcessState::Running ? std::shared_ptr<KernelObject>{} : handles_.get(handle);
}

bool KernelProcess::closeHandle(HandleTable::Handle handle) {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == ProcessState::Running && handles_.close(handle);
}

size_t KernelProcess::handleCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return handles_.size();
}

} // namespace nosso::hle
