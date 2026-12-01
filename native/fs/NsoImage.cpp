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

    // Validate both file and guest-memory ranges before allocating or decoding
    // segment payloads. Malformed NSO tables must not alias the header or one
    // another, and 32-bit address arithmetic must not wrap.
    struct SegmentRange { uint64_t begin; uint64_t end; };
    std::array<SegmentRange, 3> fileRanges{};
    std::array<SegmentRange, 3> memoryRanges{};
    const size_t descriptorOffsets[] = {0x10, 0x20, 0x30};
    const size_t compressedSizeOffsets[] = {0x60, 0x64, 0x68};
    for (size_t i = 0; i < 3; ++i) {
        uint8_t descriptor[12]{};
        uint8_t storedBytes[4]{};
        if (!source->read(descriptorOffsets[i], descriptor, sizeof(descriptor)) ||
            !source->read(compressedSizeOffsets[i], storedBytes, sizeof(storedBytes)))
            return false;
        const uint64_t fileOffset = readU32(descriptor);
        const uint64_t memoryOffset = readU32(descriptor + 4);
        const uint64_t memorySize = readU32(descriptor + 8);
        const uint64_t storedSize = readU32(storedBytes);
        if (memorySize > MaximumSegmentSize || storedSize > MaximumSegmentSize)
            return false;
        if (memorySize == 0) {
            if (storedSize != 0) return false;
            continue;
        }
        if (storedSize == 0 || fileOffset < HeaderSize ||
            fileOffset > source->size() || storedSize > source->size() - fileOffset ||
            memoryOffset > UINT32_MAX - memorySize)
            return false;
        fileRanges[i] = {fileOffset, fileOffset + storedSize};
        memoryRanges[i] = {memoryOffset, memoryOffset + memorySize};
    }
    for (size_t i = 0; i < 3; ++i) {
        if (fileRanges[i].begin == fileRanges[i].end) continue;
        for (size_t j = i + 1; j < 3; ++j) {
            if (fileRanges[j].begin == fileRanges[j].end) continue;
            if (fileRanges[i].begin < fileRanges[j].end &&
                fileRanges[j].begin < fileRanges[i].end) return false;
            if (memoryRanges[i].begin < memoryRanges[j].end &&
                memoryRanges[j].begin < memoryRanges[i].end) return false;
        }
    }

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
