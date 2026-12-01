#include "XciImage.hpp"
#include "MemoryByteSource.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b[o + i] = static_cast<uint8_t>(v >> (i * 8));
}
void put64(std::vector<uint8_t>& b, size_t o, uint64_t v) {
    for (unsigned i = 0; i < 8; ++i) b[o + i] = static_cast<uint8_t>(v >> (i * 8));
}
std::vector<uint8_t> hfs0(const std::string& name, const std::vector<uint8_t>& payload) {
    const size_t dataOffset = 0x10 + 0x40 + name.size() + 1;
    std::vector<uint8_t> b(dataOffset + payload.size(), 0);
    b[0] = 'H'; b[1] = 'F'; b[2] = 'S'; b[3] = '0';
    put32(b, 4, 1);
    put32(b, 8, static_cast<uint32_t>(name.size() + 1));
    put64(b, 0x10, 0);
    put64(b, 0x18, payload.size());
    put32(b, 0x20, 0);
    put32(b, 0x24, 0);
    for (size_t i = 0; i < name.size(); ++i)
        b[0x50 + i] = static_cast<uint8_t>(name[i]);
    for (size_t i = 0; i < payload.size(); ++i)
        b[dataOffset + i] = payload[i];
    return b;
}
std::vector<uint8_t> validXci() {
    const std::vector<uint8_t> ncaPayload{1, 2, 3, 4};
    const auto secure = hfs0("game.nca", ncaPayload);
    const auto root = hfs0("secure", secure);
    std::vector<uint8_t> xci(0x10000 + root.size(), 0);
    xci[0x100] = 'H'; xci[0x101] = 'E'; xci[0x102] = 'A'; xci[0x103] = 'D';
    for (size_t i = 0; i < root.size(); ++i) xci[0x10000 + i] = root[i];
    return xci;
}
void valid() {
    nosso::fs::XciImage image;
    require(image.open(std::make_shared<nosso::fs::MemoryByteSource>(validXci())),
            "open XCI with secure HFS0");
    require(image.isOpen(), "XCI reports open");
    require(image.partitions().size() == 1, "root partition count");
    require(image.partitions()[0].name == "secure", "secure partition name");
    require(image.secureEntries().size() == 1, "secure file count");
    require(image.secureEntries()[0].name == "game.nca", "secure NCA entry");
    image.close();
    require(!image.isOpen(), "close XCI");
}
void invalid() {
    auto bytes = validXci();
    bytes[0x100] = 'X';
    nosso::fs::XciImage badMagic;
    require(!badMagic.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject invalid card header");

    bytes = validXci();
    bytes[0x10000 + 0x10 + 0x14] = 0xFF;
    nosso::fs::XciImage badSecure;
    require(!badSecure.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject malformed secure partition");
}
}
int main() {
    valid();
    invalid();
    std::cout << "All XCI image tests passed\n";
    return 0;
}
