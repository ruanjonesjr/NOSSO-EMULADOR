#include "NcaHeader.hpp"
#include "MemoryByteSource.hpp"
#include "Sha256.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (unsigned i=0;i<4;++i) b[o+i]=static_cast<uint8_t>(v>>(8*i));
}
void put64(std::vector<uint8_t>& b, size_t o, uint64_t v) {
    for (unsigned i=0;i<8;++i) b[o+i]=static_cast<uint8_t>(v>>(8*i));
}
std::vector<uint8_t> makeHeader() {
    std::vector<uint8_t> h(nosso::fs::NcaHeader::HeaderSize, 0);
    h[0x200]='N'; h[0x201]='C'; h[0x202]='A'; h[0x203]='3';
    h[0x204]=0; h[0x205]=0; h[0x206]=2; h[0x207]=2;
    put64(h,0x208,0x2000); put64(h,0x210,0x0100000000001000ULL);
    put32(h,0x218,7); h[0x220]=1;
    put32(h,0x240,6); put32(h,0x244,12); // 0xC00..0x1800
    put32(h,0x250,12); put32(h,0x254,16); // 0x1800..0x2000
    for (size_t i = 0; i < 2; ++i) {
        const auto digest = nosso::fs::sha256(h.data() + 0x400 + i * 0x200, 0x200);
        for (size_t j = 0; j < digest.size(); ++j)
            h[0x280 + i * 0x20 + j] = digest[j];
    }
    return h;
}
void valid() {
    auto bytes=std::make_shared<nosso::fs::MemoryByteSource>(std::vector<uint8_t>(0x2000,0));
    auto h=makeHeader(); nosso::fs::NcaHeader parsed{};
    require(nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),"parse NCA3 header");
    require(parsed.titleId==0x0100000000001000ULL && parsed.contentIndex==7,"read NCA identity");
    require(parsed.sections[0].present && parsed.sections[0].offset==0xC00 &&
            parsed.sections[0].size==0xC00,"decode section 0 range");
    require(parsed.sections[1].present && parsed.sections[1].offset==0x1800 &&
            parsed.sections[1].size==0x800,"decode section 1 range");
}
void invalid() {
    auto bytes=std::make_shared<nosso::fs::MemoryByteSource>(std::vector<uint8_t>(0x2000,0));
    auto h=makeHeader(); nosso::fs::NcaHeader parsed{};
    h[0x200]='X';
    require(!nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),"reject bad NCA magic");
    h=makeHeader(); put32(h,0x244,5);
    require(!nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),"reject reversed section");
    h=makeHeader(); put32(h,0x250,10); put32(h,0x254,16);
    require(!nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),"reject overlapping sections");
    h=makeHeader(); h[0x400] ^= 1;
    require(!nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),
            "reject filesystem header with mismatched SHA-256 digest");
    h=makeHeader(); put64(h,0x208,0x1000);
    require(!nosso::fs::NcaHeader::parseDecrypted(*bytes,h.data(),h.size(),parsed),"reject invalid content size");
}
}
int main(){valid();invalid();std::cout<<"All NCA header tests passed\n";return 0;}
