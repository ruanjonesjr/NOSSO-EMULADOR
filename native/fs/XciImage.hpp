#pragma once

#include "ByteSource.hpp"
#include "Hfs0Archive.hpp"

#include <memory>

namespace nosso::fs {

class XciImage final {
public:
    bool open(std::shared_ptr<const ByteSource> source);
    void close() noexcept;
    bool isOpen() const noexcept { return secure_.isOpen(); }
    const std::vector<Hfs0Entry>& partitions() const noexcept { return root_.entries(); }
    const std::vector<Hfs0Entry>& secureEntries() const noexcept { return secure_.entries(); }

private:
    std::shared_ptr<const ByteSource> source_;
    std::shared_ptr<const ByteSource> rootSource_;
    std::shared_ptr<const ByteSource> secureSource_;
    Hfs0Archive root_;
    Hfs0Archive secure_;
};

} // namespace nosso::fs
