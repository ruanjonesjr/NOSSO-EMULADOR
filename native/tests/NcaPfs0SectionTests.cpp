#include "MemoryByteSource.hpp"
#include "NcaPfs0Section.hpp"
#include "Pfs0Archive.hpp"
#include "Sha256.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) b[o + i] = static_cast<uint8_t>(v >> (8U * i));
}
void put64(std::vector<uint8_t>& b, size_t o, uint64_t v) {
    for (unsigned i = 0; i < 8; ++i) b[o + i] = static_cast<uint8_t>(v >> (8U * i));
}
std::vector<uint8_t> makeSection() {
    constexpr size_t pfsOffset = 0x200;
    std::vector<uint8_t> section(0x300, 0);
    // PFS0 filesystem header.
    section[pfsOffset] = 'P'; section[pfsOffset + 1] = 'F';
    section[pfsOffset + 2] = 'S'; section[pfsOffset + 3] = '0';
    put32(section, pfsOffset + 4, 1); // one file
    put32(section, pfsOffset + 8, 9); // "main.nso\\0"
    put64(section, pfsOffset + 0x10, 0); // file data offset
    put64(section, pfsOffset + 0x18, 4); // file size
    put32(section, pfsOffset + 0x20, 0); // name offset
    const char name[] = "main.nso";
    for (size_t i = 0; i < sizeof(name); ++i)
        section[pfsOffset + 0x28 + i] = static_cast<uint8_t>(name[i]);
    section[pfsOffset + 0x31] = 0x4e;
    section[pfsOffset + 0x32] = 0x53;
    section[pfsOffset + 0x33] = 0x4f;
    section[pfsOffset + 0x34] = 0x30;
    const auto digest = nosso::fs::sha256(section.data() + pfsOffset, 0x35);
    for (size_t i = 0; i < digest.size(); ++i) section[i] = digest[i];
    return section;
}
std::vector<uint8_t> makeFsHeader() {
    std::vector<uint8_t> header(0x200, 0);
    header[0] = 2; // version
    header[2] = 1; // PartitionFS
    header[3] = 2; // hierarchical SHA-256
    header[4] = 1; // no section encryption
    put32(header, 0x08 + 0x20, 0x200); // block size
    put32(header, 0x08 + 0x24, 2);     // layer count
    put64(header, 0x08 + 0x28, 0);     // hash table offset
    put64(header, 0x08 + 0x30, 32);    // one SHA-256 digest
    put64(header, 0x08 + 0x38, 0x200);// PFS0 offset
    put64(header, 0x08 + 0x40, 0x35); // PFS0 size
    return header;
}
void testOpensPfs0WithinPlaintextSection() {
    auto bytes = makeSection();
    auto section = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    auto header = makeFsHeader();
    nosso::fs::NcaPfs0Info info{};
    require(nosso::fs::NcaPfs0Section::parse(*section, header.data(), header.size(), info),
            "parse valid NCA PFS0 superblock");
    auto pfsSource = nosso::fs::NcaPfs0Section::openFilesystem(section, info);
    require(static_cast<bool>(pfsSource), "open bounded PFS0 filesystem view");
    nosso::fs::Pfs0Archive archive;
    require(archive.open(pfsSource), "parse embedded PFS0 archive");
    require(archive.entries().size() == 1, "embedded archive exposes one file");
    require(archive.entries()[0].name == "main.nso", "embedded archive filename");
    std::vector<uint8_t> executable;
    require(archive.readFile(archive.entries()[0], executable), "read embedded NSO payload");
    require(executable.size() == 4 && executable[0] == 'N' &&
            executable[1] == 'S' && executable[2] == 'O' && executable[3] == '0',
            "embedded NSO bytes are correct");
}
void testVerifiesPlaintextBlockHashes() {
    auto bytes = makeSection();
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(bytes);
    auto header = makeFsHeader();
    nosso::fs::NcaPfs0Info info{};
    require(nosso::fs::NcaPfs0Section::parse(*source, header.data(), header.size(), info),
            "parse section before hash verification");
    require(nosso::fs::NcaPfs0Section::verifyDataBlocks(*source, info),
            "accept PFS0 data matching SHA-256 block digest");

    bytes[0x220] ^= 0x01;
    auto modified = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    require(!nosso::fs::NcaPfs0Section::verifyDataBlocks(*modified, info),
            "reject PFS0 data modified after hash creation");
}

void testRejectsInvalidSuperblocks() {
    auto section = std::make_shared<nosso::fs::MemoryByteSource>(
            std::vector<uint8_t>(0x300, 0));
    auto header = makeFsHeader();
    nosso::fs::NcaPfs0Info info{};
    header[2] = 0;
    require(!nosso::fs::NcaPfs0Section::parse(*section, header.data(), header.size(), info),
            "reject RomFS header as PFS0");
    header = makeFsHeader();
    put64(header, 0x08 + 0x38, 0x2f0);
    require(!nosso::fs::NcaPfs0Section::parse(*section, header.data(), header.size(), info),
            "reject PFS0 range outside section");
    header = makeFsHeader();
    put64(header, 0x08 + 0x30, 64);
    require(!nosso::fs::NcaPfs0Section::parse(*section, header.data(), header.size(), info),
            "reject inconsistent hash table size");
}
}
int main() {
    testOpensPfs0WithinPlaintextSection();
    testRejectsInvalidSuperblocks();
    testVerifiesPlaintextBlockHashes();
    std::cout << "All NCA PFS0 section tests passed\n";
    return 0;
}
