#include "XciImage.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace nosso::fs {
namespace {
constexpr uint64_t CardHeaderOffset = 0x100;
constexpr uint64_t PartitionFsOffset = 0x10000;

class SubrangeByteSource final : public ByteSource {
public:
    SubrangeByteSource(std::shared_ptr<const ByteSource> parent,
                       uint64_t offset, uint64_t length)
        : parent_(std::move(parent)), offset_(offset), length_(length) {}

    uint64_t size() const noexcept override { return length_; }

    bool read(uint64_t offset, void* destination, size_t length) const override {
        if (!parent_ || (length != 0 && destination == nullptr) ||
            offset > length_ || length > length_ - offset ||
            offset_ > std::numeric_limits<uint64_t>::max() - offset) return false;
        const uint64_t absoluteOffset = offset_ + offset;
        if (length > std::numeric_limits<uint64_t>::max() - absoluteOffset) return false;
        return parent_->read(absoluteOffset, destination, length);
    }

private:
    std::shared_ptr<const ByteSource> parent_;
    uint64_t offset_;
    uint64_t length_;
};
}

bool XciImage::open(std::shared_ptr<const ByteSource> source) {
    close();
    if (!source || source->size() < PartitionFsOffset + 0x10) return false;

    uint8_t magic[4]{};
    if (!source->read(CardHeaderOffset, magic, sizeof(magic)) ||
        std::memcmp(magic, "HEAD", sizeof(magic)) != 0) return false;

    auto rootSource = std::make_shared<SubrangeByteSource>(
            source, PartitionFsOffset, source->size() - PartitionFsOffset);
    Hfs0Archive root;
    if (!root.open(rootSource)) return false;

    const Hfs0Entry* secureEntry = root.find("secure");
    if (secureEntry == nullptr) return false;
    auto secureSource = std::make_shared<SubrangeByteSource>(
            rootSource, secureEntry->offset, secureEntry->size);
    Hfs0Archive secure;
    if (!secure.open(secureSource)) return false;

    source_ = std::move(source);
    rootSource_ = std::move(rootSource);
    secureSource_ = std::move(secureSource);
    root_ = std::move(root);
    secure_ = std::move(secure);
    return true;
}

void XciImage::close() noexcept {
    secure_.close();
    root_.close();
    secureSource_.reset();
    rootSource_.reset();
    source_.reset();
}

} // namespace nosso::fs
