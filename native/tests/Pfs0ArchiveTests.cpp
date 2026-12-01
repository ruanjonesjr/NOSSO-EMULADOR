#include "Pfs0Archive.hpp"
#include "MemoryByteSource.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (unsigned i=0;i<4;++i) b[o+i]=static_cast<uint8_t>(v>>(i*8));
}
void put64(std::vector<uint8_t>& b, size_t o, uint64_t v) {
    for (unsigned i=0;i<8;++i) b[o+i]=static_cast<uint8_t>(v>>(i*8));
}
std::vector<uint8_t> fixture() {
    const std::string name="00ab.nca", data="NCA!";
    const size_t dataOffset=0x10+0x18+name.size()+1;
    std::vector<uint8_t> b(dataOffset+data.size(),0);
    b[0]='P'; b[1]='F'; b[2]='S'; b[3]='0';
    put32(b,4,1); put32(b,8,static_cast<uint32_t>(name.size()+1));
    put64(b,0x10,0); put64(b,0x18,data.size()); put32(b,0x20,0);
    for(size_t i=0;i<name.size();++i)b[0x28+i]=static_cast<uint8_t>(name[i]);
    for(size_t i=0;i<data.size();++i)b[dataOffset+i]=static_cast<uint8_t>(data[i]);
    return b;
}
void valid() {
    nosso::fs::Pfs0Archive a;
    require(a.open(std::make_shared<nosso::fs::MemoryByteSource>(fixture())),"open PFS0");
    require(a.entries().size()==1,"PFS0 entry count");
    const auto* e=a.find("00ab.nca");
    require(e!=nullptr,"find NCA entry");
    std::vector<uint8_t> data;
    require(a.readFile(*e,data),"read NCA entry");
    require(data.size()==4 && data[0]=='N' && data[3]=='!',"NCA payload bytes");
    auto view = a.openFileSource(*e);
    require(view && view->size() == 4, "create bounded NCA byte source");
    uint8_t part[2]{};
    require(view->read(1, part, 2) && part[0] == 'C' && part[1] == 'A', "read NCA byte source");
    require(!view->read(3, part, 2), "reject read past NCA boundary");
}
void overlappingPayloads() {
    const std::string first = "a.nca", second = "b.nca";
    const uint32_t stringsSize = static_cast<uint32_t>(first.size() + second.size() + 2);
    const size_t dataOffset = 0x10 + 2 * 0x18 + stringsSize;
    std::vector<uint8_t> bytes(dataOffset + 8, 0);
    bytes[0] = 'P'; bytes[1] = 'F'; bytes[2] = 'S'; bytes[3] = '0';
    put32(bytes, 4, 2); put32(bytes, 8, stringsSize);
    // The second entry begins two bytes into the first entry's four-byte data.
    put64(bytes, 0x10, 0); put64(bytes, 0x18, 4); put32(bytes, 0x20, 0);
    put64(bytes, 0x28, 2); put64(bytes, 0x30, 4);
    put32(bytes, 0x38, static_cast<uint32_t>(first.size() + 1));
    size_t cursor = 0x40;
    for (char ch : first) bytes[cursor++] = static_cast<uint8_t>(ch);
    bytes[cursor++] = 0;
    for (char ch : second) bytes[cursor++] = static_cast<uint8_t>(ch);
    bytes[cursor] = 0;
    nosso::fs::Pfs0Archive archive;
    require(!archive.open(std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes))),
            "reject overlapping PFS0 payload ranges");
}
void invalid() {
    auto b=fixture(); b[0]='X';
    nosso::fs::Pfs0Archive a;
    require(!a.open(std::make_shared<nosso::fs::MemoryByteSource>(b)),"reject wrong PFS0 magic");
    b=fixture(); put64(b,0x18,UINT64_MAX);
    nosso::fs::Pfs0Archive bounds;
    require(!bounds.open(std::make_shared<nosso::fs::MemoryByteSource>(b)),"reject out-of-range PFS0 entry");
}
}
int main(){valid();invalid();overlappingPayloads();std::cout<<"All PFS0 archive tests passed\n";return 0;}
