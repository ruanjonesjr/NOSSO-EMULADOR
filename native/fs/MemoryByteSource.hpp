#pragma once

#include "ByteSource.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace nosso::fs {

class MemoryByteSource final : public ByteSource {
public:
    explicit MemoryByteSource(std::vector<uint8_t> data) : data_(std::move(data)) {}
    uint64_t size() const noexcept override { return data_.size(); }
    bool read(uint64_t offset, void* destination, size_t length) const override;

private:
    std::vector<uint8_t> data_;
};

} // namespace nosso::fs
