#include "NsoLoader.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace nosso::fs {
namespace {
// Keep malformed guest metadata from forcing multi-gigabyte allocations on
// Android. The same ceiling is applied to each NSO segment by NsoImage.
constexpr uint64_t MaximumBssSize = 512ULL * 1024ULL * 1024ULL;
constexpr size_t ZeroFillChunkSize = 64U * 1024U;

uint64_t pageAlign(uint64_t value) {
    if (value > std::numeric_limits<uint64_t>::max() - (GuestMemory::PageSize - 1))
        return 0;
    return (value + GuestMemory::PageSize - 1) & ~(GuestMemory::PageSize - 1);
}

bool addOverflow(uint64_t a, uint64_t b, uint64_t& result) {
    if (a > std::numeric_limits<uint64_t>::max() - b) return true;
    result = a + b;
    return false;
}

struct Range { uint64_t begin; uint64_t end; };
}

NsoLoadResult NsoLoader::load(hle::KernelProcess& process, const NsoImage& image,
                              uint64_t imageBase, uint64_t stackBase,
                              uint64_t stackSize) {
    NsoLoadResult result{};
    if (!image.isOpen() || process.state() != hle::ProcessState::Running ||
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
        if ((segment->memoryOffset % GuestMemory::PageSize) != 0 ||
            segment->bytes.size() != segment->memorySize) return result;
        const uint64_t alignedSize = pageAlign(segment->memorySize);
        uint64_t start = 0, end = 0;
        if (alignedSize == 0 || addOverflow(imageBase, segment->memoryOffset, start) ||
            addOverflow(start, alignedSize, end)) return result;
        ranges.push_back({start, end});
        imageEnd = std::max(imageEnd, end);
        if (segment == &image.text()) hasText = true;
    }
    if (!hasText || ranges.empty()) return result;

    std::sort(ranges.begin(), ranges.end(),
              [](const Range& a, const Range& b) { return a.begin < b.begin; });
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].begin < ranges[i - 1].end) return result;

    if (image.bssSize() > MaximumBssSize) return result;
    const uint64_t bssSize = pageAlign(image.bssSize());
    if (image.bssSize() != 0 && bssSize == 0) return result;
    const uint64_t bssStart = imageEnd;
    uint64_t bssEnd = 0, stackEnd = 0;
    if (addOverflow(bssStart, bssSize, bssEnd) ||
        addOverflow(stackBase, stackSize, stackEnd)) return result;

    const Range stackRange{stackBase, stackEnd};
    for (const Range& range : ranges)
        if (stackRange.begin < range.end && stackRange.end > range.begin) return result;
    if (bssSize != 0 && stackRange.begin < bssEnd && stackRange.end > bssStart) return result;
    if (bssSize != 0 && bssStart < stackEnd && bssEnd > stackBase) return result;

    std::vector<Range> mapped;
    mapped.reserve(5);
    bool ok = true;
    for (size_t i = 0; i < 3 && ok; ++i) {
        const NsoSegment& segment = *segments[i];
        if (segment.memorySize == 0) continue;
        const uint64_t address = imageBase + segment.memoryOffset;
        const uint64_t mappedSize = pageAlign(segment.memorySize);
        if (!process.mapMemory(address, mappedSize, MemoryPermission::ReadWrite)) {
            ok = false;
            break;
        }
        mapped.push_back({address, address + mappedSize});
        ok = process.writeMemory(address, segment.bytes.data(), segment.bytes.size()) &&
             process.protectMemory(address, mappedSize, permissions[i]);
    }

    if (ok && bssSize != 0) {
        ok = process.mapMemory(bssStart, bssSize, MemoryPermission::ReadWrite);
        if (ok) {
            mapped.push_back({bssStart, bssEnd});
            // Zero BSS incrementally: never allocate a second buffer as large
            // as the guest BSS (which can be hundreds of MiB).
            const std::vector<uint8_t> zeroes(ZeroFillChunkSize, 0);
            uint64_t offset = 0;
            while (ok && offset < bssSize) {
                const size_t chunk = static_cast<size_t>(
                        std::min<uint64_t>(zeroes.size(), bssSize - offset));
                ok = process.writeMemory(bssStart + offset, zeroes.data(), chunk);
                offset += chunk;
            }
        }
    }
    if (ok) {
        ok = process.mapMemory(stackBase, stackSize, MemoryPermission::ReadWrite);
        if (ok) mapped.push_back(stackRange);
    }

    if (!ok) {
        for (auto it = mapped.rbegin(); it != mapped.rend(); ++it)
            process.unmapMemory(it->begin, it->end - it->begin);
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
