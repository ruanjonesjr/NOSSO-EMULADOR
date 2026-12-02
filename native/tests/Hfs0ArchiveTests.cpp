#include "Hfs0Archive.hpp"
#include "MemoryByteSource.hpp"
#include "Sha256.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}
void put64(std::vector<uint8_t>& bytes, size_t offset, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}
std::vector<uint8_t> makeArchive() {
    const std::string name = "secure";
    const std::string payload = "abc";
    const size_t dataOffset = 0x10 + 0x40 + name.size() + 1;
    std::vector<uint8_t> bytes(dataOffset + payload.size(), 0);
    bytes[0] = 'H'; bytes[1] = 'F'; bytes[2] = 'S'; bytes[3] = '0';
    put32(bytes, 4, 1);
    put32(bytes, 8, static_cast<uint32_t>(name.size() + 1));
    put64(bytes, 0x10, 0);
    put64(bytes, 0x18, payload.size());
    put32(bytes, 0x20, 0);
    put32(bytes, 0x24, static_cast<uint32_t>(payload.size()));
    for (size_t i = 0; i < name.size(); ++i) bytes[0x50 + i] = static_cast<uint8_t>(name[i]);
    for (size_t i = 0; i < payload.size(); ++i) bytes[dataOffset + i] = static_cast<uint8_t>(payload[i]);
    const auto digest = nosso::fs::sha256(bytes.data() + dataOffset, payload.size());
    for (size_t i = 0; i < digest.size(); ++i) bytes[0x10 + 0x20 + i] = digest[i];
    return bytes;
}
void testValidArchive() {
    nosso::fs::Hfs0Archive archive;
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(makeArchive());
    require(archive.open(source), "open valid HFS0");
    require(archive.entries().size() == 1, "HFS0 entry count");
    const auto* entry = archive.find("secure");
    require(entry != nullptr, "find HFS0 entry");
    require(entry->hashedRegionSize == 3, "hashed region size");
    require(entry->hashedRegionOffset == 0, "hashed region offset");
    std::vector<uint8_t> data;
    require(archive.readFile(*entry, data), "read HFS0 entry");
    require(data.size() == 3 && data[0] == 'a' && data[2] == 'c', "HFS0 payload");
    auto view = archive.openFileSource(*entry);
    require(view && view->size() == 3, "create bounded HFS0 byte source");
    uint8_t middle = 0;
    require(view->read(1, &middle, 1) && middle == 'b', "read HFS0 byte source");
    require(!view->read(3, &middle, 1), "reject read past HFS0 boundary");
}

std::vector<uint8_t> makeOverlappingArchive() {
    const size_t dataOffset = 0x10 + 2 * 0x40 + 4;
    std::vector<uint8_t> bytes(dataOffset + 8, 0);
    bytes[0] = 'H'; bytes[1] = 'F'; bytes[2] = 'S'; bytes[3] = '0';
    put32(bytes, 4, 2);
    put32(bytes, 8, 4);
    put64(bytes, 0x10, 0);
    put64(bytes, 0x18, 4);
    put32(bytes, 0x20, 0);
    put32(bytes, 0x24, 4);
    put64(bytes, 0x50, 2);
    put64(bytes, 0x58, 4);
    put32(bytes, 0x60, 2);
    put32(bytes, 0x64, 4);
    bytes[0x90] = 'a'; bytes[0x91] = 0;
    bytes[0x92] = 'b'; bytes[0x93] = 0;
    return bytes;
}
void testRejectsOverlappingPayloads() {
    nosso::fs::Hfs0Archive archive;
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(makeOverlappingArchive());
    require(!archive.open(source), "reject overlapping HFS0 payload ranges");
}

void testSha256KnownVector() {
    const std::string input = "abc";
    const auto digest = nosso::fs::sha256(
            reinterpret_cast<const uint8_t*>(input.data()), input.size());
    const uint8_t expected[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    require(std::equal(digest.begin(), digest.end(), expected),
            "SHA-256 matches the standard abc test vector");
}

void testRejectsTamperedHashedRegion() {
    auto bytes = makeArchive();
    const size_t dataOffset = 0x10 + 0x40 + std::string("secure").size() + 1;
    bytes[dataOffset] ^= 0x01;
    nosso::fs::Hfs0Archive archive;
    require(!archive.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject HFS0 payload whose hashed region was modified");
}

void testRejectsInvalidArchive() {
    auto bytes = makeArchive();
    bytes[0] = 'X';
    nosso::fs::Hfs0Archive badMagic;
    require(!badMagic.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject invalid HFS0 magic");

    bytes = makeArchive();
    put32(bytes, 0x28, 2);
    nosso::fs::Hfs0Archive badHashOffset;
    require(!badHashOffset.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject hash region offset beyond file");

    bytes = makeArchive();
    put32(bytes, 0x24, 0xFFFFFFFFU);
    nosso::fs::Hfs0Archive badHashRegion;
    require(!badHashRegion.open(std::make_shared<nosso::fs::MemoryByteSource>(bytes)),
            "reject hash region larger than file");
}
}
int main() {
    testValidArchive();
    testRejectsInvalidArchive();
    testSha256KnownVector();
    testRejectsTamperedHashedRegion();
    testRejectsOverlappingPayloads();
    std::cout << "All HFS0 archive tests passed\n";
    return 0;
}
