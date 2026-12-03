#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace nosso {

enum class MemoryPermission : uint8_t {
    None = 0, Read = 1, Write = 2, Execute = 4,
    ReadWrite = 3, ReadExecute = 5, ReadWriteExecute = 7
};

constexpr MemoryPermission operator|(MemoryPermission a, MemoryPermission b) {
    return static_cast<MemoryPermission>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}

class GuestMemory final {
public:
    static constexpr uint64_t PageSize = 0x1000;
    static constexpr uint64_t DefaultLimit = 4ULL * 1024ULL * 1024ULL * 1024ULL;

    bool map(uint64_t address, uint64_t size, MemoryPermission permission);
    bool unmap(uint64_t address, uint64_t size);
    bool protect(uint64_t address, uint64_t size, MemoryPermission permission);
    void clear() noexcept;
    bool read(uint64_t address, void* destination, size_t size) const;
    bool write(uint64_t address, const void* source, size_t size);
    bool fetch32(uint64_t address, uint32_t& instruction) const;
    bool isMapped(uint64_t address, size_t size, MemoryPermission permission) const;
    uint64_t mappedBytes() const noexcept;
    uint64_t memoryLimit() const noexcept { return memoryLimit_; }
    uint64_t availableBytes() const noexcept {
        const uint64_t used = mappedBytes();
        return used >= memoryLimit_ ? 0 : memoryLimit_ - used;
    }
    size_t pageCount() const noexcept { return pages_.size(); }
    bool setMemoryLimit(uint64_t bytes) noexcept;

private:
    struct Page {
        std::array<uint8_t, PageSize> bytes{};
        MemoryPermission permission{MemoryPermission::None};
    };

    bool checkRange(uint64_t address, size_t size, MemoryPermission required) const;
    std::unordered_map<uint64_t, std::unique_ptr<Page>> pages_;
    uint64_t memoryLimit_{DefaultLimit};
};

} // namespace nosso
