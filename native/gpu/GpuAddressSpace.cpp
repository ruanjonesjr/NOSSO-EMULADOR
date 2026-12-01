#include "GpuAddressSpace.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace nosso {
namespace {
bool hasPermission(GpuMemoryPermission actual,
                   GpuMemoryPermission required) noexcept {
    const auto a = static_cast<uint8_t>(actual);
    const auto r = static_cast<uint8_t>(required);
    return (a & r) == r;
}

bool validRange(uint64_t address, uint64_t size) noexcept {
    return size != 0 && address <= std::numeric_limits<uint64_t>::max() - size;
}
}

bool GpuAddressSpace::map(uint64_t address, uint64_t size,
                          GpuMemoryPermission permission) {
    if (!validRange(address, size) || (address % PageSize) != 0 ||
        (size % PageSize) != 0 ||
        permission == GpuMemoryPermission::None ||
        (static_cast<uint8_t>(permission) & static_cast<uint8_t>(~uint8_t{3})) != 0 ||
        size > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return false;
    }

    const auto next = mappings_.lower_bound(address);
    if (next != mappings_.end() && next->first < address + size) return false;
    if (next != mappings_.begin()) {
        const auto previous = std::prev(next);
        if (previous->first + previous->second.size > address) return false;
    }

    try {
        Mapping mapping;
        mapping.size = size;
        mapping.permission = permission;
        mapping.bytes.resize(static_cast<std::size_t>(size), 0);
        mappings_.emplace(address, std::move(mapping));
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
    return true;
}

bool GpuAddressSpace::unmap(uint64_t address, uint64_t size) noexcept {
    const auto it = mappings_.find(address);
    if (it == mappings_.end() || it->second.size != size) return false;
    mappings_.erase(it);
    return true;
}

bool GpuAddressSpace::protect(uint64_t address, uint64_t size,
                              GpuMemoryPermission permission) noexcept {
    const auto it = mappings_.find(address);
    if (it == mappings_.end() || it->second.size != size) return false;
    it->second.permission = permission;
    return true;
}

bool GpuAddressSpace::checkRange(uint64_t address, std::size_t size,
                                 GpuMemoryPermission permission) const noexcept {
    if (size == 0 || address > std::numeric_limits<uint64_t>::max() - size)
        return false;
    uint64_t cursor = address;
    const uint64_t end = address + size;
    while (cursor < end) {
        auto it = mappings_.upper_bound(cursor);
        if (it == mappings_.begin()) return false;
        --it;
        const uint64_t base = it->first;
        const Mapping& mapping = it->second;
        if (cursor < base || cursor - base >= mapping.size ||
            !hasPermission(mapping.permission, permission)) return false;
        const uint64_t available = mapping.size - (cursor - base);
        cursor += std::min<uint64_t>(available, end - cursor);
    }
    return true;
}

bool GpuAddressSpace::read(uint64_t address, void* destination,
                           std::size_t size) const {
    if (destination == nullptr ||
        !checkRange(address, size, GpuMemoryPermission::Read)) return false;
    auto* output = static_cast<uint8_t*>(destination);
    std::size_t remaining = size;
    uint64_t cursor = address;
    while (remaining != 0) {
        auto it = mappings_.upper_bound(cursor);
        --it;
        const std::size_t offset = static_cast<std::size_t>(cursor - it->first);
        const std::size_t amount = std::min(
            remaining, it->second.bytes.size() - offset);
        std::memcpy(output, it->second.bytes.data() + offset, amount);
        output += amount;
        cursor += amount;
        remaining -= amount;
    }
    return true;
}

bool GpuAddressSpace::write(uint64_t address, const void* source,
                            std::size_t size) {
    if (source == nullptr ||
        !checkRange(address, size, GpuMemoryPermission::Write)) return false;
    const auto* input = static_cast<const uint8_t*>(source);
    std::size_t remaining = size;
    uint64_t cursor = address;
    while (remaining != 0) {
        auto it = mappings_.upper_bound(cursor);
        --it;
        const std::size_t offset = static_cast<std::size_t>(cursor - it->first);
        const std::size_t amount = std::min(
            remaining, it->second.bytes.size() - offset);
        std::memcpy(it->second.bytes.data() + offset, input, amount);
        input += amount;
        cursor += amount;
        remaining -= amount;
    }
    return true;
}

bool GpuAddressSpace::readWords(uint64_t address,
                                std::vector<uint32_t>& words,
                                std::size_t wordCount) const {
    if (wordCount > std::numeric_limits<std::size_t>::max() / sizeof(uint32_t))
        return false;
    const std::size_t byteCount = wordCount * sizeof(uint32_t);
    if ((address & 3U) != 0) return false;
    try {
        words.resize(wordCount);
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
    if (byteCount == 0) return true;
    if (!read(address, words.data(), byteCount)) {
        words.clear();
        return false;
    }
    return true;
}

bool GpuAddressSpace::isMapped(uint64_t address, std::size_t size,
                               GpuMemoryPermission permission) const noexcept {
    return checkRange(address, size, permission);
}

uint64_t GpuAddressSpace::mappedBytes() const noexcept {
    uint64_t total = 0;
    for (const auto& entry : mappings_) total += entry.second.size;
    return total;
}

void GpuAddressSpace::clear() noexcept {
    mappings_.clear();
}

} // namespace nosso
