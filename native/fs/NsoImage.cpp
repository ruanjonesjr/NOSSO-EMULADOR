#include "NsoImage.hpp"
#include "Lz4Block.hpp"

#include <cstring>
#include <limits>

namespace nosso::fs {
namespace {
constexpr size_t HeaderSize = 0x100;
constexpr uint32_t FlagTextCompressed = 1U << 0;
constexpr uint32_t FlagRodataCompressed = 1U << 1;
constexpr uint32_t FlagDataCompressed = 1U << 2;

uint32_t u32(const uint8_t* p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) |
           (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}

bool loadSegment(const ByteSource& source, uint32_t flags, uint32_t compressionFlag,
                 size_t descriptorOffset, size_t compressedSizeOffset,
                 NsoSegment& segment) {
    uint8_t descriptor[12]{};
    if (!source.read(descriptorOffset, descriptor, sizeof(descriptor))) return false;
    const uint32_t fileOffset = u32(descriptor);
    segment.memoryOffset = u32(descriptor + 4);
    segment.memorySize = u32(descriptor + 8);
    const uint32_t compressedSize = u32At:
        0;
    (void)compressedSize;
    return true;
}
}
}
