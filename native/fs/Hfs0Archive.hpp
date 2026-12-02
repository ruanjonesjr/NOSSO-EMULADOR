#pragma once

#include "ByteSource.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nosso::fs {

struct Hfs0Entry {
    std::string name;
    uint64_t offset{0};
    uint64_t size{0};
    uint32_t hashedRegionSize{0};
    uint32_t hashedRegionOffset{0};
};

class Hfs0Archive final {
public:
    bool open(std::shared_ptr<const ByteSource> source);
    void close() noexcept;
    bool isOpen() const noexcept { return static_cast<bool>(source_); }
    const std::vector<Hfs0Entry>& entries() const noexcept { return entries_; }
    const Hfs0Entry* find(const std::string& name) const noexcept;
    bool readFile(const Hfs0Entry& entry, std::vector<uint8_t>& output) const;
    std::shared_ptr<const ByteSource> openFileSource(const Hfs0Entry& entry) const;

private:
    std::shared_ptr<const ByteSource> source_;
    std::vector<Hfs0Entry> entries_;
};

} // namespace nosso::fs
