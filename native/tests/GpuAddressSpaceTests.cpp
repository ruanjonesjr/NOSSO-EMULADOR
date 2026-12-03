#include "GpuAddressSpace.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void testMappingAndPermissions() {
    nosso::GpuAddressSpace memory;
    require(memory.map(0x10000, 0x2000, nosso::GpuMemoryPermission::ReadWrite),
            "map aligned GPU region");
    require(!memory.map(0x11000, 0x1000, nosso::GpuMemoryPermission::ReadWrite),
            "reject overlapping region");
    require(!memory.map(0x10001, 0x1000, nosso::GpuMemoryPermission::ReadWrite),
            "reject unaligned region");
    require(memory.mappingCount() == 1 && memory.mappedBytes() == 0x2000,
            "mapping accounting");
    const std::array<uint32_t, 3> input{{0x12345678U, 0xAABBCCDDU, 0x01020304U}};
    require(memory.write(0x10FFC, input.data(), sizeof(input)),
            "write across adjacent pages in one mapping");
    std::array<uint32_t, 3> output{};
    require(memory.read(0x10FFC, output.data(), sizeof(output)),
            "read across adjacent pages in one mapping");
    require(output == input, "GPU memory round trip");
    require(memory.protect(0x10000, 0x2000, nosso::GpuMemoryPermission::Read),
            "protect mapping read-only");
    require(!memory.write(0x10000, input.data(), sizeof(uint32_t)),
            "deny write after protection");
    require(memory.read(0x10000, output.data(), sizeof(uint32_t)),
            "allow read after protection");
}

void testGpuMemoryBudget() {
    nosso::GpuAddressSpace memory;
    require(memory.setMemoryLimit(2 * nosso::GpuAddressSpace::PageSize), "set GPU memory budget");
    require(memory.availableBytes() == 2 * nosso::GpuAddressSpace::PageSize, "initial GPU budget");
    require(memory.map(0x80000, nosso::GpuAddressSpace::PageSize,
                       nosso::GpuMemoryPermission::ReadWrite), "map GPU budget page");
    require(memory.mappedBytes() == nosso::GpuAddressSpace::PageSize, "GPU mapped-byte accounting");
    require(!memory.map(0x81000, 2 * nosso::GpuAddressSpace::PageSize,
                        nosso::GpuMemoryPermission::ReadWrite), "reject GPU over-budget mapping");
    require(memory.mappingCount() == 1, "failed GPU allocation leaves mapping table unchanged");
    require(!memory.setMemoryLimit(nosso::GpuAddressSpace::PageSize / 2), "reject unaligned GPU budget");
    require(!memory.setMemoryLimit(nosso::GpuAddressSpace::PageSize / 2), "reject budget below mapped bytes");
    require(memory.unmap(0x80000, nosso::GpuAddressSpace::PageSize), "free GPU budget page");
    require(memory.availableBytes() == 2 * nosso::GpuAddressSpace::PageSize, "GPU budget recovered");
}

void testWordFetchAndBounds() {
    nosso::GpuAddressSpace memory;
    require(memory.map(0x40000, 0x1000, nosso::GpuMemoryPermission::ReadWrite),
            "map command buffer");
    const std::array<uint32_t, 2> commands{{0xCAFEBABEU, 0xDEADBEEFU}};
    require(memory.write(0x40020, commands.data(), sizeof(commands)),
            "write command words");
    std::vector<uint32_t> words;
    require(memory.readWords(0x40020, words, 2), "fetch command words");
    require(words.size() == 2 && words[0] == commands[0] &&
            words[1] == commands[1], "command words preserved");
    require(!memory.readWords(0x40002, words, 1), "reject unaligned command address");
    require(!memory.read(0x40FF8, words.data(), 16), "reject unmapped tail");
    require(!memory.map(std::numeric_limits<uint64_t>::max() - 0xFFF,
                       0x2000, nosso::GpuMemoryPermission::ReadWrite),
            "reject overflowing GPU range");
    require(memory.unmap(0x40000, 0x1000), "unmap exact region");
    require(memory.mappingCount() == 0, "unmap removes region");
}
}

int main() {
    testMappingAndPermissions();
    testGpuMemoryBudget();
    testWordFetchAndBounds();
    std::cout << "GPU address space tests passed\n";
    return 0;
}
