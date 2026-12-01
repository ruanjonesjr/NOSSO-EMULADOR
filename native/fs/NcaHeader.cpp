#include "NcaHeader.hpp"

#include <algorithm>
#include <cstring>

namespace nosso::fs {
namespace {
uint32_t readU32(const uint8_t* p) noexcept {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) |
           (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}
uint64_t readU64(const uint8_t* p) noexcept {
    return uint64_t{readU32(p)} | (uint64_t{readU32(p + 4)} << 32);
}
}

bool NcaHeader::parseDecrypted(const ByteSource& nca,
                               const uint8_t* header,
                               size_t headerSize,
                               NcaHeader& output) noexcept {
    if (!header || headerSize < HeaderSize || nca.size() < HeaderSize) return false;
    if (std::memcmp(header + 0x200, "NCA2", 4) != 0 &&
        std::memcmp(header + 0x200, "NCA3", 4) != 0) return false;

    NcaHeader parsed{};
    parsed.formatVersion = header[0x204];
    parsed.distributionType = header[0x205];
    parsed.contentType = header[0x206];
    parsed.cryptoType = header[0x207];
    parsed.keyGeneration = header[0x220];
    parsed.contentSize = readU64(header + 0x208);
    parsed.titleId = readU64(header + 0x210);
    parsed.contentIndex = readU32(header + 0x218);
    parsed.keyAreaKeyIndex = header[0x221];

    if (parsed.contentSize < HeaderSize || parsed.contentSize > nca.size()) return false;

    std::array<NcaSection, 4> sections{};
    for (size_t i = 0; i < sections.size(); ++i) {
        const uint8_t* entry = header + 0x240 + i * 0x10;
        const uint32_t mediaStart = readU32(entry);
        const uint32_t mediaEnd = readU32(entry + 4);
        if (mediaStart == 0 && mediaEnd == 0) continue;
        if (mediaEnd <= mediaStart) return false;

        const uint64_t start = uint64_t{mediaStart} * MediaUnitSize;
        const uint64_t end = uint64_t{mediaEnd} * MediaUnitSize;
        if (start < HeaderSize || end > parsed.contentSize || end <= start) return false;
        sections[i] = {start, end - start, true};
    }

    for (size_t i = 0; i < sections.size(); ++i) {
        if (!sections[i].present) continue;
        const uint64_t a0 = sections[i].offset;
        const uint64_t a1 = a0 + sections[i].size;
        for (size_t j = i + 1; j < sections.size(); ++j) {
            if (!sections[j].present) continue;
            const uint64_t b0 = sections[j].offset;
            const uint64_t b1 = b0 + sections[j].size;
            if (a0 < b1 && b0 < a1) return false;
        }
    }

    parsed.sections = sections;
    output = parsed;
    return true;
}

} // namespace nosso::fs
