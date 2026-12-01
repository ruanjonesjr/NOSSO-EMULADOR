#pragma once

#include "ByteSource.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace nosso::fs {

struct NcaSection {
    uint64_t offset{0};
    uint64_t size{0};
    bool present{false};
};

struct NcaHeader {
    static constexpr size_t HeaderSize = 0xC00;
    static constexpr uint64_t MediaUnitSize = 0x200;

    uint8_t formatVersion{0};
    uint8_t distributionType{0};
    uint8_t contentType{0};
    uint8_t cryptoType{0};
    uint8_t keyGeneration{0};
    uint64_t contentSize{0};
    uint64_t titleId{0};
    uint32_t contentIndex{0};
    uint8_t keyAreaKeyIndex{0};
    std::array<NcaSection, 4> sections{};

    // The NCA header body is encrypted in retail content. The caller must
    // provide a legally obtained, already-decrypted 0xC00-byte header.
    static bool parseDecrypted(const ByteSource& nca,
                               const uint8_t* header,
                               size_t headerSize,
                               NcaHeader& output) noexcept;
};

} // namespace nosso::fs
