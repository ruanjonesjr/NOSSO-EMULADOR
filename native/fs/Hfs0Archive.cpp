#include "Hfs0Archive.hpp"
#include "SubrangeByteSource.hpp"
#include "Sha256.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace nosso::fs {
namespace {
uint32_t readU32(const uint8_t* p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8) |
           (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}
uint64_t readU64(const uint8_t* p) {
    return uint64_t{readU32(p)} | (uint64_t{readU32(p + 4)} << 32);
}
constexpr uint64_t HeaderSize = 0x10;
constexpr uint64_t EntrySize = 0x40;
}

bool Hfs0Archive::open(std::shared_ptr<const ByteSource> source) {
    close();
    if (!source || source->size() < HeaderSize) return false;

    uint8_t header[HeaderSize]{};
    if (!source->read(0, header, sizeof(header)) ||
        std::memcmp(header, "HFS0", 4) != 0) return false;

    const uint32_t fileCount = readU32(header + 4);
    const uint32_t stringTableSize = readU32(header + 8);
    if (fileCount > 100000U) return false;

    const uint64_t entriesBytes = uint64_t{fileCount} * EntrySize;
    if (entriesBytes > source->size() - HeaderSize) return false;
    const uint64_t stringTableOffset = HeaderSize + entriesBytes;
    if (stringTableSize > source->size() - stringTableOffset) return false;
    const uint64_t dataOffset = stringTableOffset + stringTableSize;

    std::vector<uint8_t> rawEntries(static_cast<size_t>(entriesBytes));
    std::vector<uint8_t> strings(stringTableSize);
    if ((!rawEntries.empty() && !source->read(HeaderSize, rawEntries.data(), rawEntries.size())) ||
        (!strings.empty() && !source->read(stringTableOffset, strings.data(), strings.size()))) return false;

    std::vector<Hfs0Entry> parsed;
    parsed.reserve(fileCount);
    struct DataRange { uint64_t begin; uint64_t end; };
    std::vector<DataRange> dataRanges;
    dataRanges.reserve(fileCount);
    for (uint32_t i = 0; i < fileCount; ++i) {
        const uint8_t* item = rawEntries.data() + (uint64_t{i} * EntrySize);
        const uint64_t relativeOffset = readU64(item);
        const uint64_t fileSize = readU64(item + 8);
        const uint32_t nameOffset = readU32(item + 16);
        const uint32_t hashedRegionSize = readU32(item + 20);
        const uint32_t hashedRegionOffset = readU32(item + 24);
        if (nameOffset >= strings.size() ||
            relativeOffset > source->size() - dataOffset ||
            fileSize > source->size() - dataOffset - relativeOffset ||
            hashedRegionOffset > fileSize ||
            hashedRegionSize > fileSize - hashedRegionOffset) return false;

        const char* nameStart = reinterpret_cast<const char*>(strings.data() + nameOffset);
        const size_t remaining = strings.size() - nameOffset;
        const void* terminator = std::memchr(nameStart, '\0', remaining);
        if (terminator == nullptr) return false;
        const size_t nameLength = static_cast<const char*>(terminator) - nameStart;
        if (nameLength == 0) return false;

        Hfs0Entry entry;
        entry.name.assign(nameStart, nameLength);
        entry.offset = dataOffset + relativeOffset;
        entry.size = fileSize;
        entry.hashedRegionSize = hashedRegionSize;
        entry.hashedRegionOffset = hashedRegionOffset;
        // HFS0 stores SHA-256 over the selected region at entry offset + 0x28.
        // A zero-sized region is intentionally treated as "no hash to verify".
        if (hashedRegionSize != 0) {
            std::vector<uint8_t> hashedData(hashedRegionSize);
            if (!source->read(entry.offset + hashedRegionOffset,
                              hashedData.data(), hashedData.size())) return false;
            const auto digest = sha256(hashedData.data(), hashedData.size());
            if (!std::equal(digest.begin(), digest.end(), item + 0x20)) return false;
        }
        if (fileSize != 0) {
            const DataRange range{relativeOffset, relativeOffset + fileSize};
            for (const DataRange& previous : dataRanges) {
                if (range.begin < previous.end && previous.begin < range.end)
                    return false;
            }
            dataRanges.push_back(range);
        }
        parsed.push_back(std::move(entry));
    }

    source_ = std::move(source);
    entries_ = std::move(parsed);
    return true;
}

void Hfs0Archive::close() noexcept {
    entries_.clear();
    source_.reset();
}

const Hfs0Entry* Hfs0Archive::find(const std::string& name) const noexcept {
    const auto it = std::find_if(entries_.begin(), entries_.end(),
        [&name](const Hfs0Entry& entry) { return entry.name == name; });
    return it == entries_.end() ? nullptr : &*it;
}

bool Hfs0Archive::readFile(const Hfs0Entry& entry, std::vector<uint8_t>& output) const {
    if (!source_ || entry.offset > source_->size() ||
        entry.size > source_->size() - entry.offset ||
        entry.size > std::numeric_limits<size_t>::max()) return false;
    std::vector<uint8_t> data(static_cast<size_t>(entry.size));
    if (!data.empty() && !source_->read(entry.offset, data.data(), data.size())) return false;
    output = std::move(data);
    return true;
}

std::shared_ptr<const ByteSource> Hfs0Archive::openFileSource(const Hfs0Entry& entry) const {
    if (!source_ || entry.offset > source_->size() || entry.size > source_->size() - entry.offset) return {};
    auto view = std::make_shared<SubrangeByteSource>(source_, entry.offset, entry.size);
    return view->isValid() ? view : std::shared_ptr<const ByteSource>{};
}
} // namespace nosso::fs
