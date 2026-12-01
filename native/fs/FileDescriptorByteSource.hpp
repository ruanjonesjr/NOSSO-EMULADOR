#pragma once
#include "ByteSource.hpp"
namespace nosso::fs {
class FileDescriptorByteSource final : public ByteSource {
public:
    FileDescriptorByteSource(int fileDescriptor, uint64_t length, uint64_t baseOffset = 0) noexcept
        : fileDescriptor_(fileDescriptor), length_(length), baseOffset_(baseOffset) {}
    uint64_t size() const noexcept override { return length_; }
    bool read(uint64_t offset, void* destination, size_t length) const override;
private:
    int fileDescriptor_;
    uint64_t length_;
    uint64_t baseOffset_;
};
}
