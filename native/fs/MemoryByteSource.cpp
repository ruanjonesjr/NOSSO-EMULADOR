#include "MemoryByteSource.hpp"

#include <cstring>
#include <limits>

namespace nosso::fs {

bool MemoryByteSource::read(uint64_t offset, void* destination, size_t length) const {
    if (destination == nullptr || offset > data_.size() ||
        length > data_.size() - static_cast<size_t>(offset)) return false;
    if (length != 0) std::memcpy(destination, data_.data() + static_cast<size_t>(offset), length);
    return true;
}

} // namespace nosso::fs
