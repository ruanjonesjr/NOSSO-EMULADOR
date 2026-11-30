#include "NsoLoader.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace nosso::fs {
namespace {
bool alignedRange(uint32_t offset, uint32_t size) {
    return (offset % GuestMemory::PageSize) == 0 &&
           (size % GuestMemory::PageSize) == 0 && size != 0;
}

bool addOverflow(uint64_t a, uint64_t b, uint64_t& result) {
    if (a > std::numeric_limits<uint64_t>::max() - b) return true;
    result = a + b;
    return false;
}

struct Range {
    uint64_t begin;
    uint64_t end;
};
}

NsoLoadResult NsoLoader::load(EmulatorCore& core, const NsoImage& image,
                              uint64_t imageBase, uint64_t stackBase,
                              uint64_t stackSize) {
    NsoLoadResult result{};
    if (!image.isOpen() || core.state() != CoreState::Ready ||
        stackSize == 0 || (stackBase % GuestMemory::PageSize) != 0 ||
        (stackSize % GuestMemory::PageSize) != 0 ||
        (imageBase % GuestMemory::PageSize) != 0) return result;

    const NsoSegment* segments[] = {&image.text(), &image.rodata(), &image.data()};
    const MemoryPermission permissions[] = {
        MemoryPermission::ReadExecute, MemoryPermission::Read, MemoryPermission::ReadWrite
    };

    std::vector<Range> ranges;
    ranges.reserve(5);
    uint64_t imageEnd = imageBase;
    bool hasText = false;

    for (const NsoSegment* segment : segments) {
        if (segment->memorySize == 0) continue;
        if (!alignedRange(segment->memoryOffset, segment->memorySize) ||
            segment->bytes.size() != segment->memorySize) return result;

        uint64_t start = 0, end = 0;
        if (addOverflow(imageBase, segment->memoryOffset, start) ||
            addOverflow(start, segment->memorySize, end)) return result;
        ranges.push_back({start, end});
        imageEnd = std::max(imageEnd, end);
        if (segment == &image.text()) hasText = true;
    }
    if (!hasText || ranges.empty()) return result;

    std::sort(ranges.begin(), ranges.end(),
              [](const Range& a, const Range& b) { return a.begin < b.begin; });
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].begin < ranges[i - 1].end) return result;

    uint64_t bssSize = (uint64_t{image.bssSize()} + GuestMemory::PageSize - 1) &
                       ~(GuestMemory::PageSize - 1);
    const uint64_t bssStart = imageEnd;
    uint64_t bssEnd = 0, stackEnd = 0;
    if (addOverflow(bssStart, bssSize, bssEnd) ||
        addOverflow(stackBase, stackSize, stackEnd)) return result;

    const Range stackRange{stackBase, stackEnd};
    for (const Range& range : ranges)
        if (stackRange.begin < range.end && stackRange.end > range.begin) return result;
    if (bssSize != 0 && stackRange.begin < bssEnd && stackRange.end > bssStart)
        return result;

    std::vector<Range> mapped;
    mapped.reserve(5);
    bool ok = true;

    for (size_t i = 0; i < 3 && ok; ++i) {
        const NsoSegment& segment = *segments[i];
        if (segment.memorySize == 0) continue;
        const uint64_t address = imageBase + segment.memoryOffset;
        if (!core.mapGuestMemory(address, segment.memorySize, MemoryPermission::ReadWrite)) {
            ok = false;
            break;
        }
        mapped.push_back({address, address + segment.memorySize});
        ok = core.loadCode(address, segment.bytes.data(), segment.bytes.size()) &&
             core.memory().protect(address, segment.memorySize, permissions[i]);
    }

    if (ok && bssSize != 0) {
        ok = core.mapGuestMemory(bssStart, bssSize, MemoryPermission::ReadWrite);
        if (ok) {
            mapped.push_back({bssStart, bssEnd});
            std::vector<uint8_t> zeroes(static_cast<size_t>(bssSize), 0);
            ok = core.loadCode(bssStart, zeroes.data(), zeroes.size());
        }
    }
    if (ok) {
        ok = core.mapGuestMemory(stackBase, stackSize, MemoryPermission::ReadWrite);
        if (ok) mapped.push_back(stackRange);
    }

    if (!ok) {
        for (auto it = mapped.rbegin(); it != mapped.rend(); ++it)
            core.memory().unmap(it->begin, it->end - it->begin);
        return result;
    }

    result.success = true;
    result.imageBase = imageBase;
    result.imageSize = imageEnd - imageBase + bssSize;
    result.entryPoint = imageBase + image.text().memoryOffset;
    result.stackPointer = stackEnd;
    return result;
}

} // namespace nosso::fs
