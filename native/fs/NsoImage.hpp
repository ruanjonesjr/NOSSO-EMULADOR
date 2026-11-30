#pragma once

#include "ByteSource.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace nosso::fs {

struct NsoSegment {
    uint32_t memoryOffset{0};
    uint32_t memorySize{0};
    std::vector<uint8_t> bytes;
};

class NsoImage final {
public:
    bool open(std::shared_ptr<const ByteSource> source);
    bool isOpen() const noexcept { return open_; }
    uint32_t bssSize() const noexcept { return bssSize_; }
    const std::array<uint8_t, 32>& buildId() const noexcept { return buildId_; }
    const NsoSegment& text() const noexcept { return text_; }
    const NsoSegment& rodata() const noexcept { return rodata_; }
    const NsoSegment& data() const noexcept { return data_; }
    void close() noexcept;

private:
    bool open_{false};
    uint32_t bssSize_{0};
    std::array<uint8_t, 32> buildId_{};
    NsoSegment text_, rodata_, data_;
};

} // namespace nosso::fs
