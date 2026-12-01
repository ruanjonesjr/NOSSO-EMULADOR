#pragma once

#include "ByteSource.hpp"
#include "NcaHeader.hpp"
#include "SubrangeByteSource.hpp"

#include <memory>

namespace nosso::fs {

// Bounded view of one NCA section. This exposes the stored section bytes;
// it does not decrypt them or claim that they are a filesystem image.
class NcaSectionView final {
public:
    static std::shared_ptr<const ByteSource> open(
        std::shared_ptr<const ByteSource> nca,
        const NcaSection& section) noexcept {
        if (!nca || !section.present || section.size == 0 ||
            section.offset > nca->size() ||
            section.size > nca->size() - section.offset) {
            return {};
        }

        auto view = std::make_shared<SubrangeByteSource>(
            std::move(nca), section.offset, section.size);
        if (!view->isValid()) return {};
        return view;
    }
};

} // namespace nosso::fs
