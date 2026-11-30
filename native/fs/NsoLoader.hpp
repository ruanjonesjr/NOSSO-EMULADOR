#pragma once

#include "NsoImage.hpp"
#include "../hle/KernelProcess.hpp"

#include <cstdint>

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
    // Loads into the target process address space, never into a core-global map.
    static NsoLoadResult load(hle::KernelProcess& process,
                              const NsoImage& image,
                              uint64_t imageBase,
                              uint64_t stackBase,
                              uint64_t stackSize);
};

} // namespace nosso::fs
