#pragma once
#include "ByteSource.hpp"
#include <memory>
#include <utility>
namespace nosso::fs {
class SubrangeByteSource final : public ByteSource {
public:
    SubrangeByteSource(std::shared_ptr<const ByteSource> parent, uint64_t base, uint64_t length) noexcept
        : parent_(std::move(parent)), base_(base), length_(length) {
        if (!parent_ || base_ > parent_->size() || length_ > parent_->size() - base_) {
            parent_.reset(); base_ = 0; length_ = 0;
        }
    }
    bool isValid() const noexcept { return static_cast<bool>(parent_); }
    uint64_t size() const noexcept override { return parent_ ? length_ : 0; }
    bool read(uint64_t offset, void* destination, size_t length) const override {
        if (!parent_ || (length != 0 && destination == nullptr) || offset > length_ ||
            static_cast<uint64_t>(length) > length_ - offset) return false;
        return length == 0 || parent_->read(base_ + offset, destination, length);
    }
private:
    std::shared_ptr<const ByteSource> parent_;
    uint64_t base_{0};
    uint64_t length_{0};
};
} // namespace nosso::fs
