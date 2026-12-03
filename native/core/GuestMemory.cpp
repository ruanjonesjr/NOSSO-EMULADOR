#include "GuestMemory.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace nosso {
namespace {
bool hasPermission(MemoryPermission actual, MemoryPermission required) noexcept {
    const auto a = static_cast<uint8_t>(actual);
    const auto r = static_cast<uint8_t>(required);
    return (a & r) == r;
}
bool validPermission(MemoryPermission permission) noexcept {
    return (static_cast<uint8_t>(permission) & ~uint8_t{7}) == 0;
}
bool validRange(uint64_t address, uint64_t size) noexcept {
    return size != 0 && address <= std::numeric_limits<uint64_t>::max() - size;
}
}

bool GuestMemory::map(uint64_t address, uint64_t size, MemoryPermission permission) {
    if (!validRange(address, size) || (address % PageSize) != 0 ||
        (size % PageSize) != 0 || !validPermission(permission) ||
        size > availableBytes() ||
        size / PageSize > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
        return false;

    const uint64_t first = address / PageSize;
    const uint64_t count = size / PageSize;
    for (uint64_t i = 0; i < count; ++i)
        if (pages_.find(first + i) != pages_.end()) return false;

    // Allocate every page before publishing any of them. A failed allocation
    // leaves the address space unchanged instead of creating a partial mapping.
    std::vector<std::unique_ptr<Page>> pending;
    try {
        pending.reserve(static_cast<size_t>(count));
        for (uint64_t i = 0; i < count; ++i) {
            auto page = std::make_unique<Page>();
            page->permission = permission;
            pending.push_back(std::move(page));
        }
        pages_.reserve(pages_.size() + pending.size());
        for (uint64_t i = 0; i < count; ++i)
            pages_.emplace(first + i, std::move(pending[static_cast<size_t>(i)]));
    } catch (const std::bad_alloc&) {
        for (uint64_t i = 0; i < count; ++i) pages_.erase(first + i);
        return false;
    } catch (const std::length_error&) {
        for (uint64_t i = 0; i < count; ++i) pages_.erase(first + i);
        return false;
    }
    return true;
}

bool GuestMemory::unmap(uint64_t address, uint64_t size) {
    if (!validRange(address, size) || (address % PageSize) != 0 ||
        (size % PageSize) != 0) return false;
    const uint64_t first = address / PageSize, count = size / PageSize;
    for (uint64_t i = 0; i < count; ++i)
        if (pages_.find(first + i) == pages_.end()) return false;
    for (uint64_t i = 0; i < count; ++i) pages_.erase(first + i);
    return true;
}

bool GuestMemory::protect(uint64_t address, uint64_t size, MemoryPermission permission) {
    if (!validRange(address, size) || (address % PageSize) != 0 ||
        (size % PageSize) != 0 || !validPermission(permission)) return false;
    const uint64_t first = address / PageSize, count = size / PageSize;
    for (uint64_t i = 0; i < count; ++i)
        if (pages_.find(first + i) == pages_.end()) return false;
    for (uint64_t i = 0; i < count; ++i) pages_.at(first + i)->permission = permission;
    return true;
}

void GuestMemory::clear() noexcept { pages_.clear(); }

bool GuestMemory::setMemoryLimit(uint64_t bytes) noexcept {
    if (bytes < mappedBytes() || bytes == 0 || (bytes % PageSize) != 0) return false;
    memoryLimit_ = bytes;
    return true;
}

bool GuestMemory::checkRange(uint64_t address, size_t size, MemoryPermission required) const {
    if (size == 0 || address > std::numeric_limits<uint64_t>::max() - size) return false;
    uint64_t cursor = address, end = address + size;
    while (cursor < end) {
        const auto it = pages_.find(cursor / PageSize);
        if (it == pages_.end() || !hasPermission(it->second->permission, required)) return false;
        cursor += std::min<uint64_t>(PageSize - (cursor % PageSize), end - cursor);
    }
    return true;
}

bool GuestMemory::read(uint64_t address, void* destination, size_t size) const {
    if (destination == nullptr || !checkRange(address, size, MemoryPermission::Read)) return false;
    auto* out = static_cast<uint8_t*>(destination);
    size_t remaining = size;
    uint64_t cursor = address;
    while (remaining != 0) {
        const auto it = pages_.find(cursor / PageSize);
        const size_t offset = static_cast<size_t>(cursor % PageSize);
        const size_t amount = std::min(remaining, static_cast<size_t>(PageSize) - offset);
        std::memcpy(out, it->second->bytes.data() + offset, amount);
        out += amount; cursor += amount; remaining -= amount;
    }
    return true;
}

bool GuestMemory::write(uint64_t address, const void* source, size_t size) {
    if (source == nullptr || !checkRange(address, size, MemoryPermission::Write)) return false;
    const auto* in = static_cast<const uint8_t*>(source);
    size_t remaining = size;
    uint64_t cursor = address;
    while (remaining != 0) {
        const auto it = pages_.find(cursor / PageSize);
        const size_t offset = static_cast<size_t>(cursor % PageSize);
        const size_t amount = std::min(remaining, static_cast<size_t>(PageSize) - offset);
        std::memcpy(it->second->bytes.data() + offset, in, amount);
        in += amount; cursor += amount; remaining -= amount;
    }
    return true;
}

bool GuestMemory::fetch32(uint64_t address, uint32_t& instruction) const {
    if ((address & 3U) != 0 || !checkRange(address, sizeof(instruction), MemoryPermission::Execute))
        return false;
    const auto it = pages_.find(address / PageSize);
    const size_t offset = static_cast<size_t>(address % PageSize);
    std::memcpy(&instruction, it->second->bytes.data() + offset, sizeof(instruction));
    return true;
}

bool GuestMemory::isMapped(uint64_t address, size_t size, MemoryPermission permission) const {
    return checkRange(address, size, permission);
}
uint64_t GuestMemory::mappedBytes() const noexcept {
    return static_cast<uint64_t>(pages_.size()) * PageSize;
}
} // namespace nosso
