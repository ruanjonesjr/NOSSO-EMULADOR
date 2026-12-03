#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace nosso {
enum class GpuMemoryPermission : uint8_t { None = 0, Read = 1, Write = 2, ReadWrite = 3 };
constexpr GpuMemoryPermission operator|(GpuMemoryPermission a, GpuMemoryPermission b) noexcept {
    return static_cast<GpuMemoryPermission>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}

class GpuAddressSpace final {
public:
    static constexpr uint64_t PageSize = 0x1000;
    static constexpr uint64_t DefaultLimit = 1024ULL * 1024ULL * 1024ULL;
    struct MappingInfo { uint64_t address{0}; uint64_t size{0}; GpuMemoryPermission permission{GpuMemoryPermission::None}; };

    bool map(uint64_t address, uint64_t size, GpuMemoryPermission permission);
    bool unmap(uint64_t address, uint64_t size) noexcept;
    bool protect(uint64_t address, uint64_t size, GpuMemoryPermission permission) noexcept;
    bool read(uint64_t address, void* destination, std::size_t size) const;
    bool write(uint64_t address, const void* source, std::size_t size);
    bool readWords(uint64_t address, std::vector<uint32_t>& words, std::size_t wordCount) const;
    bool isMapped(uint64_t address, std::size_t size, GpuMemoryPermission permission) const noexcept;
    uint64_t mappedBytes() const noexcept;
    uint64_t memoryLimit() const noexcept { return memoryLimit_; }
    uint64_t availableBytes() const noexcept { const auto used=mappedBytes(); return used>=memoryLimit_?0:memoryLimit_-used; }
    std::size_t mappingCount() const noexcept { return mappings_.size(); }
    bool setMemoryLimit(uint64_t bytes) noexcept;
    void clear() noexcept;

private:
    struct Mapping { uint64_t size{0}; GpuMemoryPermission permission{GpuMemoryPermission::None}; std::vector<uint8_t> bytes; };
    bool checkRange(uint64_t address, std::size_t size, GpuMemoryPermission permission) const noexcept;
    std::map<uint64_t, Mapping> mappings_;
    uint64_t memoryLimit_{DefaultLimit};
};
} // namespace nosso
