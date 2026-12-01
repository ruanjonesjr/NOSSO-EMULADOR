#include "NcaPfs0Section.hpp"
#include "SubrangeByteSource.hpp"

#include <cstring>
#include <limits>

namespace nosso::fs {
namespace {
uint32_t readU32(const uint8_t* p) noexcept {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) |
           (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}
uint64_t readU64(const uint8_t* p) noexcept {
    return uint64_t{readU32(p)} | (uint64_t{readU32(p + 4)} << 32);
}
bool rangeFits(uint64_t offset, uint64_t size, uint64_t limit) noexcept {
    return offset <= limit && size <= limit - offset;
}
}

bool NcaPfs0Section::parse(const ByteSource& section,
                           const uint8_t* fsHeader,
                           size_t fsHeaderSize,
                           NcaPfs0Info& output) noexcept {
    // The NCA filesystem header is exactly one 0x200-byte block. The
    // PFS0 superblock starts at +0x08 and its two layer regions at +0x28.
    if (!fsHeader || fsHeaderSize < 0x200 || section.size() < 0x10)
        return false;

    const uint16_t version = static_cast<uint16_t>(fsHeader[0]) |
            (static_cast<uint16_t>(fsHeader[1]) << 8);
    const uint8_t fsType = fsHeader[2];       // 1 = PartitionFS/PFS0
    const uint8_t hashType = fsHeader[3];     // 2 = hierarchical SHA-256
    const uint8_t encryptionType = fsHeader[4];
    if (version != 2 || fsType != 1 || hashType != 2 || encryptionType > 6)
        return false;

    const uint8_t* superblock = fsHeader + 0x08;
    const uint32_t blockSize = readU32(superblock + 0x20);
    const uint32_t layerCount = readU32(superblock + 0x24);
    const uint64_t hashOffset = readU64(superblock + 0x28);
    const uint64_t hashSize = readU64(superblock + 0x30);
    const uint64_t pfsOffset = readU64(superblock + 0x38);
    const uint64_t pfsSize = readU64(superblock + 0x40);

    if (blockSize < 0x200 || blockSize > 0x100000 ||
        (blockSize & (blockSize - 1)) != 0 || layerCount != 2 ||
        pfsSize < 0x10 || !rangeFits(hashOffset, hashSize, section.size()) ||
        !rangeFits(pfsOffset, pfsSize, section.size()))
        return false;

    // A hierarchical SHA-256 table has one 32-byte digest per PFS0 block.
    const uint64_t blockCount = pfsSize / blockSize +
            ((pfsSize % blockSize) != 0 ? 1U : 0U);
    if (blockCount > std::numeric_limits<uint64_t>::max() / 32U ||
        hashSize != blockCount * 32U ||
        hashOffset + hashSize > pfsOffset)
        return false;

    NcaPfs0Info parsed{};
    parsed.blockSize = blockSize;
    parsed.hashTableOffset = hashOffset;
    parsed.hashTableSize = hashSize;
    parsed.pfs0Offset = pfsOffset;
    parsed.pfs0Size = pfsSize;
    output = parsed;
    return true;
}

std::shared_ptr<const ByteSource> NcaPfs0Section::openFilesystem(
        std::shared_ptr<const ByteSource> section,
        const NcaPfs0Info& info) noexcept {
    if (!section || info.pfs0Size < 0x10 ||
        !rangeFits(info.pfs0Offset, info.pfs0Size, section->size()))
        return {};
    auto view = std::make_shared<SubrangeByteSource>(
            std::move(section), info.pfs0Offset, info.pfs0Size);
    return view->isValid() ? view : std::shared_ptr<const ByteSource>{};
}

} // namespace nosso::fs
