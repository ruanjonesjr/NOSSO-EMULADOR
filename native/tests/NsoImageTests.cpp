#include "MemoryByteSource.hpp"
#include "NsoImage.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
void writeU32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}
std::vector<uint8_t> makeNso() {
    std::vector<uint8_t> bytes(0x104, 0);
    bytes[0] = 'N'; bytes[1] = 'S'; bytes[2] = 'O'; bytes[3] = '0';
    writeU32(bytes, 0x10, 0x100); // text file offset
    writeU32(bytes, 0x14, 0);     // text memory offset
    writeU32(bytes, 0x18, 4);     // text memory size
    writeU32(bytes, 0x60, 4);     // text stored size
    bytes[0x100] = 0x1f; bytes[0x101] = 0x20;
    bytes[0x102] = 0x03; bytes[0x103] = 0xd5; // AArch64 NOP
    return bytes;
}
bool open(std::vector<uint8_t> bytes) {
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    nosso::fs::NsoImage image;
    return image.open(source);
}
void testValidImage() {
    auto bytes = makeNso();
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    nosso::fs::NsoImage image;
    require(image.open(source), "valid NSO loads");
    require(image.text().bytes.size() == 4, "text payload size preserved");
}
void testRejectsHeaderOverlap() {
    auto bytes = makeNso();
    writeU32(bytes, 0x10, 0x80);
    require(!open(std::move(bytes)), "segment cannot overlap NSO header");
}
void testRejectsFileOverlap() {
    auto bytes = makeNso();
    writeU32(bytes, 0x20, 0x102);
    writeU32(bytes, 0x24, 0x1000);
    writeU32(bytes, 0x28, 4);
    writeU32(bytes, 0x64, 2);
    require(!open(std::move(bytes)), "stored segment ranges cannot overlap");
}
void testRejectsMemoryOverlap() {
    auto bytes = makeNso();
    writeU32(bytes, 0x20, 0x102);
    writeU32(bytes, 0x24, 2);
    writeU32(bytes, 0x28, 4);
    writeU32(bytes, 0x64, 2);
    require(!open(std::move(bytes)), "guest memory segment ranges cannot overlap");
}
void testRejectsAddressOverflow() {
    auto bytes = makeNso();
    writeU32(bytes, 0x14, 0xfffffff0U);
    writeU32(bytes, 0x18, 0x40);
    require(!open(std::move(bytes)), "guest memory range cannot wrap 32-bit address space");
}
}
int main() {
    testValidImage();
    testRejectsHeaderOverlap();
    testRejectsFileOverlap();
    testRejectsMemoryOverlap();
    testRejectsAddressOverflow();
    std::cout << "All NSO image tests passed\n";
    return 0;
}
