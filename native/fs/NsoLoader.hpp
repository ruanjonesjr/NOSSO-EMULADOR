#pragma once

#include "NsoImage.hpp"
#include "../core/EmulatorCore.hpp"

#include <cstdint>
#include <memory>

namespace nosso::fs {

struct NsoLoadResult {
    bool success{false};
    uint64_t entryPoint{0};
    uint64_t imageBase{0};
    uint64_t imageSize{0};
    uint64_t stackPointer{0};
};

class NsoLoader final {
public:
    // Maps an already parsed NSO into the guest address space.
    // Segment offsets and boundaries must be page aligned to avoid
    // assigning conflicting permissions to a shared guest page.
    static NsoLoadResult load(EmulatorCore& core,
                              const NsoImage& image,
                              uint64_t imageBase,
                              uint64_t stackBase,
                              uint64_t stackSize);
};

} // namespace nosso::fs
