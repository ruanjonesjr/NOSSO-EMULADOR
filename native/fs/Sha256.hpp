#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nosso::fs {

inline std::array<uint8_t, 32> sha256(const uint8_t* data, size_t length) noexcept {
    constexpr uint32_t k[64] = {
        0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
        0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
        0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
        0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
        0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
        0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
        0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
        0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U
    };
    auto rotr=[](uint32_t x,unsigned n){ return (x>>n)|(x<<(32U-n)); };
    uint32_t h[8]={0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U};
    const uint64_t bitLength=static_cast<uint64_t>(length)*8U;
    const size_t padded=((length+9U+63U)/64U)*64U;
    for(size_t block=0;block<padded;block+=64U){
        uint8_t chunk[64]{};
        for(size_t i=0;i<64U;++i){
            const size_t pos=block+i;
            if(pos<length) chunk[i]=data[pos];
            else if(pos==length) chunk[i]=0x80U;
            else if(pos>=padded-8U) chunk[i]=static_cast<uint8_t>(bitLength >> ((padded-1U-pos)*8U));
        }
        uint32_t w[64]{};
        for(unsigned i=0;i<16U;++i) w[i]=(uint32_t{chunk[i*4U]}<<24)|(uint32_t{chunk[i*4U+1U]}<<16)|(uint32_t{chunk[i*4U+2U]}<<8)|chunk[i*4U+3U];
        for(unsigned i=16;i<64U;++i){
            const uint32_t s0=rotr(w[i-15U],7)^rotr(w[i-15U],18)^(w[i-15U]>>3);
            const uint32_t s1=rotr(w[i-2U],17)^rotr(w[i-2U],19)^(w[i-2U]>>10);
            w[i]=w[i-16U]+s0+w[i-7U]+s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],v=h[7];
        for(unsigned i=0;i<64U;++i){
            const uint32_t s1=rotr(e,6)^rotr(e,11)^rotr(e,25), ch=(e&f)^(~e&g);
            const uint32_t t1=v+s1+ch+k[i]+w[i], s0=rotr(a,2)^rotr(a,13)^rotr(a,22);
            const uint32_t maj=(a&b)^(a&c)^(b&c), t2=s0+maj;
            v=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=v;
    }
    std::array<uint8_t,32> out{};
    for(unsigned i=0;i<8U;++i) for(unsigned j=0;j<4U;++j) out[i*4U+j]=static_cast<uint8_t>(h[i]>>(24U-j*8U));
    return out;
}
} // namespace nosso::fs
