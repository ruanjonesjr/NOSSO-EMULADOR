#pragma once

#include "ByteSource.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace nosso::fs {

struct NcaPfs0Info {
    uint32_t blockSize{0};
    uint64_t hashTableOffset{0};
    uint64_t hashTableSize{0};
    uint64_t pfs0Offset{0};
    uint64_t pfs0Size{0};
};

// Describes a PFS0 filesystem inside an already-decrypted NCA section.
// This validates metadata and bounds only; it does not decrypt data or
// authenticate the SHA-256 hash table.
class NcaPfs0Section final {
public:
    static bool parse(const ByteSource& section,
                      const uint8_t* fsHeader,
                      size_t fsHeaderSize,
                      NcaPfs0Info& output) noexcept;

    static std::shared_ptr<const ByteSource> openFilesystem(
        std::shared_ptr<const ByteSource> section,
        const NcaPfs0Info& info) noexcept;
};

} // namespace nosso::fs
