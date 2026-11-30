#pragma once

#include <cstddef>
#include <cstdint>

namespace nosso::fs {

class ByteSource {
public:
    virtual ~ByteSource() = default;
    virtual uint64_t size() const noexcept = 0;
    virtual bool read(uint64_t offset, void* destination, size_t length) const = 0;
};

} // namespace nosso::fs
