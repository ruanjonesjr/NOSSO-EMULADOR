#include "FileDescriptorByteSource.hpp"
#include <cerrno>
#include <limits>
#include <sys/types.h>
#include <unistd.h>
namespace nosso::fs {
bool FileDescriptorByteSource::read(uint64_t offset, void* destination, size_t length) const {
    if (fileDescriptor_ < 0 || (length != 0 && destination == nullptr) ||
        offset > length_ || length > length_ - offset ||
        baseOffset_ > std::numeric_limits<uint64_t>::max() - offset ||
        baseOffset_ + offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) return false;
    auto* output = static_cast<uint8_t*>(destination);
    size_t completed = 0;
    while (completed < length) {
        const uint64_t current = baseOffset_ + offset + completed;
        if (current > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) return false;
        const ssize_t count = ::pread(fileDescriptor_, output + completed, length - completed,
                                      static_cast<off_t>(current));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        completed += static_cast<size_t>(count);
    }
    return true;
}
}
