#include "NsoImage.hpp"
#include "Lz4Block.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace nosso::fs {
namespace {
constexpr size_t HeaderSize = 0x100;
constexpr uint32_t FlagTextCompressed = 1U << 0;
constexpr uint32_t FlagRodataCompressed = 1U << 1;
constexpr uint32_t FlagDataCompressed = 1U << 2;
constexpr uint32_t MaximumSegmentSize = 512U * 1024U * 1024U;

uint32_t readU32(const uint8_t* p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) |
           (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}

bool loadSegment(const ByteSource& source, uint32_t flags, uint32_t compressionFlag,
                 size_t descriptorOffset, size_t compressedSizeOffset,
                 NsoSegment& segment) {
    uint8_t descriptor[12]{};
    uint8_t sizeBytes[4]{};
    if (!source.read(descriptorOffset, descriptor, sizeof(descriptor)) ||
        !source.read(compressedSizeOffset, sizeBytes, sizeof(sizeBytes))) return false;

    const uint32_t fileOffset = readU32(descriptor);
    segment.memoryOffset = readU32(descriptor + 4);
    segment.memorySize = readU32(descriptor + 8);
    const uint32_t storedSize = readU32(sizeBytes);
    if (segment.memorySize > MaximumSegmentSize || storedSize > MaximumSegmentSize ||
        (storedSize == 0 && segment.memorySize != 0) ||
        fileOffset > source.size() || storedSize > source.size() - fileOffset) return false;

    std::vector<uint8_t> encoded(storedSize);
    if (storedSize != 0 && !source.read(fileOffset, encoded.data(), encoded.size())) return false;

    if ((flags & compressionFlag) != 0) {
        if (!decodeLz4Block(encoded.data(), encoded.size(), segment.memorySize, segment.bytes))
            return false;
    } else {
        if (storedSize != segment.memorySize) return false;
        segment.bytes = std::move(encoded);
    }
    return true;
}
}

bool NsoImage::open(std::shared_ptr<const ByteSource> source) {
    close();
    if (!source || source->size() < HeaderSize) return false;

    uint8_t header[HeaderSize]{};
    if (!source->read(0, header, sizeof(header)) ||
        std::memcmp(header, "NSO0", 4) != 0) return false;

    const uint32_t flags = readU32(header + 0x0C);
    if ((flags & ~0x7U) != 0) return false;

    NsoSegment text, rodata, data;
    if (!loadSegment(*source, flags, FlagTextCompressed, 0x10, 0x60, text) ||
        !loadSegment(*source, flags, FlagRodataCompressed, 0x20, 0x64, rodata) ||
        !loadSegment(*source, flags, FlagDataCompressed, 0x30, 0x68, data)) return false;

    const uint32_t bss = readU32(header + 0x3C);
    std::array<uint8_t, 32> id{};
    std::memcpy(id.data(), header + 0x40, id.size());

    text_ = std::move(text);
    rodata_ = std::move(rodata);
    data_ = std::move(data);
    bssSize_ = bss;
    buildId_ = id;
    open_ = true;
    return true;
}

void NsoImage::close() noexcept {
    open_ = false;
    bssSize_ = 0;
    buildId_.fill(0);
    text_ = {};
    rodata_ = {};
    data_ = {};
}

} // namespace nosso::fs
