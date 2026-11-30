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

    uint64_t imageEnd = imageBase;
    bool hasText = false;
    for (const NsoSegment* segment : segments) {
        if (segment->memorySize == 0) continue;
        if (!alignedRange(segment->memoryOffset, segment->memorySize) ||
            segment->bytes.size() != segment->memorySize) return result;
        uint64_t start = 0, end = 0;
        if (addOverflow(imageBase, segment->memoryOffset, start) ||
            addOverflow(start, segment->memorySize, end)) return result;
        if (start < imageEnd && imageEnd != imageBase) return result;
        imageEnd = std::max(imageEnd, end);
        if (segment == &image.text()) hasText = true;
    }
    if (!hasText || imageEnd == imageBase) return result;

    uint64_t bssStart = imageEnd;
    uint64_t bssSize = (uint64_t{image.bssSize()} + GuestMemory::PageSize - 1) &
                       ~(GuestMemory::PageSize - 1);
    uint64_t bssEnd = 0;
    if (addOverflow(bssStart, bssSize, bssEnd)) return result;

    uint64_t stackEnd = 0;
    if (addOverflow(stackBase, stackSize, stackEnd) ||
        (stackBase < bssEnd && stackEnd > imageBase)) return result;

    // Map the image as a single temporary writable region, then apply
    // final per-segment protections. This makes rollback deterministic.
    const uint64_t imageSize = imageEnd - imageBase;
    if (!core.mapGuestMemory(imageBase, imageSize, MemoryPermission::ReadWriteExecute))
        return result;

    bool ok = true;
    for (size_t i = 0; i < 3 && ok; ++i) {
        const NsoSegment& segment = *segments[i];
        if (segment.memorySize == 0) continue;
        const uint64_t address = imageBase + segment.memoryOffset;
        ok = core.loadCode(address, segment.bytes.data(), segment.bytes.size()) &&
             core.memory().protect(address, segment.memorySize, permissions[i]);
    }

    if (ok && bssSize != 0) {
        ok = core.mapGuestMemory(bssStart, bssSize, MemoryPermission::ReadWrite);
        if (ok) {
            std::vector<uint8_t> zeroes(static_cast<size_t>(bssSize), 0);
            ok = core.loadCode(bssStart, zeroes.data(), zeroes.size());
        }
    }
    if (ok) ok = core.mapGuestMemory(stackBase, stackSize, MemoryPermission::ReadWrite);

    if (!ok) {
        // Core currently exposes range-level unmapping; clean up only the
        // ranges this loader reserved.
        core.memory().unmap(imageBase, imageSize);
        if (bssSize != 0) core.memory().unmap(bssStart, bssSize);
        core.memory().unmap(stackBase, stackSize);
        return result;
    }

    result.success = true;
    result.imageBase = imageBase;
    result.imageSize = imageSize + bssSize;
    result.entryPoint = imageBase + image.text().memoryOffset;
    result.stackPointer = stackEnd;
    return result;
}

} // namespace nosso::fs
