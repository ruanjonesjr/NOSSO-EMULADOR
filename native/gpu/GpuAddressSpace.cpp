#include "GpuAddressSpace.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace nosso {
namespace {
bool hasPermission(GpuMemoryPermission actual, GpuMemoryPermission required) noexcept {
    return (static_cast<uint8_t>(actual) & static_cast<uint8_t>(required)) == static_cast<uint8_t>(required);
}
bool validRange(uint64_t address, uint64_t size) noexcept {
    return size != 0 && address <= std::numeric_limits<uint64_t>::max() - size;
}
bool validPermission(GpuMemoryPermission permission) noexcept {
    return permission != GpuMemoryPermission::None &&
        (static_cast<uint8_t>(permission) & ~uint8_t{3}) == 0;
}
}
bool GpuAddressSpace::map(uint64_t address, uint64_t size, GpuMemoryPermission permission) {
    if (!validRange(address,size) || address%PageSize || size%PageSize ||
        !validPermission(permission) || size>availableBytes() ||
        size>static_cast<uint64_t>(std::numeric_limits<size_t>::max())) return false;
    const auto next=mappings_.lower_bound(address);
    if(next!=mappings_.end() && next->first<address+size) return false;
    if(next!=mappings_.begin() && std::prev(next)->first+std::prev(next)->second.size>address) return false;
    try {
        Mapping mapping; mapping.size=size; mapping.permission=permission;
        mapping.bytes.resize(static_cast<size_t>(size),0);
        mappings_.emplace(address,std::move(mapping));
    } catch(const std::bad_alloc&) { return false; }
      catch(const std::length_error&) { return false; }
    return true;
}
bool GpuAddressSpace::unmap(uint64_t address,uint64_t size) noexcept {
    const auto it=mappings_.find(address);
    if(it==mappings_.end()||it->second.size!=size) return false;
    mappings_.erase(it); return true;
}
bool GpuAddressSpace::protect(uint64_t address,uint64_t size,GpuMemoryPermission permission) noexcept {
    const auto it=mappings_.find(address);
    if(it==mappings_.end()||it->second.size!=size||!validPermission(permission)) return false;
    it->second.permission=permission; return true;
}
bool GpuAddressSpace::setMemoryLimit(uint64_t bytes) noexcept {
    if(bytes==0||bytes%PageSize||bytes<mappedBytes()) return false;
    memoryLimit_=bytes; return true;
}
bool GpuAddressSpace::checkRange(uint64_t address,size_t size,GpuMemoryPermission permission) const noexcept {
    if(size==0||address>std::numeric_limits<uint64_t>::max()-size) return false;
    uint64_t cursor=address,end=address+size;
    while(cursor<end) {
        auto it=mappings_.upper_bound(cursor);
        if(it==mappings_.begin()) return false;
        --it;
        if(cursor<it->first||cursor-it->first>=it->second.size||
           !hasPermission(it->second.permission,permission)) return false;
        cursor+=std::min<uint64_t>(it->second.size-(cursor-it->first),end-cursor);
    }
    return true;
}
bool GpuAddressSpace::read(uint64_t address,void* destination,size_t size) const {
    if(!destination||!checkRange(address,size,GpuMemoryPermission::Read)) return false;
    auto* out=static_cast<uint8_t*>(destination); size_t remaining=size; uint64_t cursor=address;
    while(remaining) { auto it=mappings_.upper_bound(cursor); --it;
        const size_t offset=static_cast<size_t>(cursor-it->first);
        const size_t amount=std::min(remaining,it->second.bytes.size()-offset);
        std::memcpy(out,it->second.bytes.data()+offset,amount);
        out+=amount; cursor+=amount; remaining-=amount;
    } return true;
}
bool GpuAddressSpace::write(uint64_t address,const void* source,size_t size) {
    if(!source||!checkRange(address,size,GpuMemoryPermission::Write)) return false;
    const auto* in=static_cast<const uint8_t*>(source); size_t remaining=size; uint64_t cursor=address;
    while(remaining) { auto it=mappings_.upper_bound(cursor); --it;
        const size_t offset=static_cast<size_t>(cursor-it->first);
        const size_t amount=std::min(remaining,it->second.bytes.size()-offset);
        std::memcpy(it->second.bytes.data()+offset,in,amount);
        in+=amount; cursor+=amount; remaining-=amount;
    } return true;
}
bool GpuAddressSpace::readWords(uint64_t address,std::vector<uint32_t>& words,size_t count) const {
    if(count>std::numeric_limits<size_t>::max()/sizeof(uint32_t)||(address&3U)) return false;
    const size_t bytes=count*sizeof(uint32_t);
    try { words.resize(count); } catch(const std::bad_alloc&) { return false; }
      catch(const std::length_error&) { return false; }
    if(bytes==0) return true;
    if(!read(address,words.data(),bytes)) { words.clear(); return false; }
    return true;
}
bool GpuAddressSpace::isMapped(uint64_t address,size_t size,GpuMemoryPermission permission) const noexcept {
    return checkRange(address,size,permission);
}
uint64_t GpuAddressSpace::mappedBytes() const noexcept {
    uint64_t total=0; for(const auto& entry:mappings_) total+=entry.second.size; return total;
}
void GpuAddressSpace::clear() noexcept { mappings_.clear(); }
} // namespace nosso
