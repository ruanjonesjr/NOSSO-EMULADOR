#include "MemoryByteSource.hpp"
#include "NsoImage.hpp"
#include "NsoLoader.hpp"
#include "../hle/KernelProcess.hpp"

#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8U));
}
std::shared_ptr<nosso::fs::NsoImage> makeImage(uint32_t bssSize = 0x1800) {
    std::vector<uint8_t> bytes(0x104, 0);
    bytes[0] = 'N'; bytes[1] = 'S'; bytes[2] = 'O'; bytes[3] = '0';
    put32(bytes, 0x10, 0x100); // text file offset
    put32(bytes, 0x14, 0);     // text memory offset
    put32(bytes, 0x18, 4);     // text memory size
    put32(bytes, 0x3c, bssSize); // BSS
    put32(bytes, 0x60, 4);     // text stored size
    bytes[0x100] = 0x1f; bytes[0x101] = 0x20;
    bytes[0x102] = 0x03; bytes[0x103] = 0xd5; // AArch64 NOP
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    auto image = std::make_shared<nosso::fs::NsoImage>();
    require(image->open(source), "fixture NSO parses");
    return image;
}
void testMapsSegmentsBssAndStack() {
    nosso::hle::KernelProcess process(7);
    require(process.start(), "process starts");
    const auto image = makeImage();
    const auto loaded = nosso::fs::NsoLoader::load(
            process, *image, 0x10000000, 0x70000000, 0x10000);
    require(loaded.success, "NSO maps into process address space");
    require(loaded.entryPoint == 0x10000000, "entry point resolves to text base");
    require(loaded.stackPointer == 0x70010000, "stack pointer is top of stack");
    uint32_t instruction = 0;
    require(process.fetchInstruction(loaded.entryPoint, instruction), "text is executable");
    require(instruction == 0xD503201FU, "text instruction bytes are preserved");
    uint8_t zero = 0xff;
    require(process.readMemory(0x10001000, &zero, 1), "BSS is mapped and readable");
    require(zero == 0, "BSS is zero initialized");
    require(process.mappedBytes() == 0x1000 + 0x2000 + 0x10000,
            "text, BSS and stack mapping sizes are exact");
}
void testRejectsExcessiveBssWithoutMapping() {
    nosso::hle::KernelProcess process(9);
    require(process.start(), "BSS-limit process starts");
    const auto image = makeImage(0x20000001U);
    const auto loaded = nosso::fs::NsoLoader::load(
            process, *image, 0x10000000, 0x70000000, 0x10000);
    require(!loaded.success, "loader rejects BSS above the 512 MiB safety limit");
    require(process.mappedBytes() == 0, "oversized BSS is rejected before mapping");
}
void testRollsBackWhenStackMappingFails() {
    nosso::hle::KernelProcess process(8);
    require(process.start(), "rollback process starts");
    require(process.mapMemory(0x70000000, 0x10000, nosso::MemoryPermission::ReadWrite),
            "reserve conflicting stack");
    const auto image = makeImage();
    const auto loaded = nosso::fs::NsoLoader::load(
            process, *image, 0x10000000, 0x70000000, 0x10000);
    require(!loaded.success, "loader rejects occupied stack range");
    require(process.mappedBytes() == 0x10000, "failed load rolls back all image mappings");
    uint32_t instruction = 0;
    require(!process.fetchInstruction(0x10000000, instruction),
            "failed load leaves no executable image mapping");
}
}
int main() {
    testMapsSegmentsBssAndStack();
    testRollsBackWhenStackMappingFails();
    std::cout << "All NSO loader tests passed\n";
    return 0;
}
